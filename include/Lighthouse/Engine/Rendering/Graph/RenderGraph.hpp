#pragma once

#include "IRenderGraphAllocator.hpp"
#include "Lighthouse/Engine/Core/Handle.hpp"
#include "Lighthouse/Engine/Rendering/Graph/IRenderGraphAllocator.hpp"
#include "Lighthouse/Engine/Rendering/IRenderCommandList.hpp"
#include "Lighthouse/Engine/Rendering/IRenderDevice.hpp"
#include "Lighthouse/Engine/Rendering/RenderTypes.hpp"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include <unordered_map>

#include <fg/Blackboard.hpp>
#include <fg/FrameGraph.hpp>
#include <fg/FrameGraphResource.hpp>

namespace Lighthouse {
class RenderGraphComposer;

using RenderGraphResource = FrameGraphResource;
constexpr RenderGraphResource kInvalidGraphResource = -1;

struct RenderGraphExecutePassContext {
  // Execute callbacks own synchronization, including dependencies on earlier
  // passes. RenderGraph records/submits commands but inserts no pass barriers.
  IRenderCommandList *commandList;
  std::vector<std::function<void()>>* retirements{};
  // Invoked after the complete graph has been submitted.
  std::function<void()> afterSubmit;
  // External synchronization for the complete graph submission.
  std::vector<SemaphoreSubmitInfo> waits, signals;
  void Defer(std::function<void()> release)
  {
    retirements->push_back(std::move(release));
  }
};
struct RenderGraphExecuteContext {
public:
  RenderGraphExecuteContext(RenderGraphComposer *renderer, IRenderDevice *device)
      : renderer(renderer), device(device) {}
  RenderGraphComposer *renderer;
  IRenderDevice *device;
  std::unique_ptr<IRenderCommandList> commandList;
  std::vector<std::function<void()>> retirements;
  std::vector<std::function<void()>> afterSubmit;
  std::vector<SemaphoreSubmitInfo> waits, signals;
  struct OutputImageState {
    ImageLayout* current;
    ImageLayout final;
  };
  std::unordered_map<ImageHandle, OutputImageState> outputImages;
};

// Resource-state policy belongs to the graph, not to a native command list.
inline void TransitionImage(IRenderCommandList& commands,ImageHandle image,
                            ImageLayout& current,ImageLayout next,
                            ImageSubresourceRange range={})
{
  if(current==next) return;
  commands.PipelineBarrier({.imageBarriers = std::array{ImageBarrierDesc{.image=image,.oldLayout=current,.newLayout=next,.subresource=range}}});
  current=next;
}
inline void GraphImageAccess(void* context,ImageHandle image,ImageLayout& layout,
                             Flags<ImageUsage> usage,ImageSubresourceRange range,bool write)
{
  auto& commands=*static_cast<RenderGraphExecuteContext*>(context)->commandList;
  if(write) {
    if(usage.Contains(ImageUsage::DepthAttachment) || usage.Contains(ImageUsage::DepthStencilAttachment))
      TransitionImage(commands,image,layout,ImageLayout::DepthStencilAttachment,range);
    else if(usage.Contains(ImageUsage::ColorAttachment))
      TransitionImage(commands,image,layout,ImageLayout::ColorAttachment,range);
  } else if(usage.Contains(ImageUsage::Sampled))
    TransitionImage(commands,image,layout,ImageLayout::ShaderReadOnly,range);
}
struct RenderGraphImage {
  using Desc = RenderGraphImageDesc;
  ImageHandle handle;
  ImageViewHandle viewHandle;
  ImageSubresourceRange subresource;
  mutable ImageLayout layout{ImageLayout::Undefined};
  // ImageViewHandle viewHandle;
  void create(const Desc &desc, void *allocator) {
    IRenderGraphAllocator *alloc =
        static_cast<IRenderGraphAllocator *>(allocator);
    RenderGraphImageAllocation allocation = alloc->AllocateImage(desc);
    handle = allocation.image;
    viewHandle = allocation.view;
    subresource = allocation.subresource;
    layout=ImageLayout::Undefined;
  }
  void destroy(const Desc &desc, void *allocator) {
    IRenderGraphAllocator *alloc =
        static_cast<IRenderGraphAllocator *>(allocator);
    // RenderGraph defers freeing the allocation until the submission retires.
    // Keep its identity for side-effect-only readers, which FrameGraph can
    // execute beyond its calculated last writer.
    alloc->FreeImage(viewHandle);
  }
  void preRead(const Desc& d,std::uint32_t,void* c) { GraphImageAccess(c,handle,layout,d.usage,subresource,false); }
  void preWrite(const Desc& d,std::uint32_t,void* c) { GraphImageAccess(c,handle,layout,d.usage,subresource,true); }
};
struct RenderGraphBuffer {
  using Desc = RenderGraphBufferDesc;
  BufferHandle handle;
  // ImageViewHandle viewHandle;
  void create(const Desc &desc, void *allocator) {
    IRenderGraphAllocator *alloc =
        static_cast<IRenderGraphAllocator *>(allocator);
    RenderGraphBufferAllocation allocation = alloc->AllocateBuffer(desc);
    handle = allocation.buffer;
  }
  void destroy(const Desc &desc, void *allocator) {
    IRenderGraphAllocator *alloc =
        static_cast<IRenderGraphAllocator *>(allocator);
    alloc->FreeBuffer(handle);
    handle = {};
  }
  void preRead(const Desc &, std::uint32_t, void *) {}
  void preWrite(const Desc &, std::uint32_t, void *) {}
};
/* struct RenderGraphBuffer {
    using Desc = GraphBufferDesc;

    BufferHandle handle;
    void create(const Desc& desc, void* allocator);
    void destroy(const Desc& desc, void* allocator);
    void preRead(const Desc&, std::uint32_t, void*) {}
    void preWrite(const Desc&, std::uint32_t, void*) {}
}; */

struct ImportedRenderGraphImage {
  struct Desc {
    uint32_t width{};
    uint32_t height{};
    ImageFormat format;
    Flags<ImageUsage> usage{};
  };
  ImageViewHandle viewHandle;
  ImageHandle handle;
  ImageSubresourceRange subresource;
  mutable ImageLayout layout{ImageLayout::Undefined};
  void create(const Desc &, void *) {}
  void destroy(const Desc &, void *) {}
  void preRead(const Desc& d,std::uint32_t,void* c) { GraphImageAccess(c,handle,layout,d.usage,subresource,false); }
  void preWrite(const Desc& d,std::uint32_t,void* c) { GraphImageAccess(c,handle,layout,d.usage,subresource,true); }
};
struct ImportedRenderGraphBuffer {
  struct Desc {
    uint64_t size{};
    Flags<BufferUsage> usage{};
  };
  BufferHandle handle;
  void create(const Desc &, void *) {}
  void destroy(const Desc &, void *) {}
  void preRead(const Desc &, std::uint32_t, void *) {}
  void preWrite(const Desc &, std::uint32_t, void *) {}
};
class WindowView;
// Resolve the currently available image at execution time. A provider may
// return an empty result on frames where its output has no acquired target.
struct ImportedOutputImage {
  struct Desc {
    ImageLayout finalLayout{ImageLayout::Present};
  };
  using Acquire = std::function<std::optional<AcquiredSwapchainImage>()>;
  ImportedOutputImage() = default;
  explicit ImportedOutputImage(WindowView* window);
  explicit ImportedOutputImage(Acquire acquire) : acquire(std::move(acquire)) {}

  Acquire acquire;
  std::function<void()> written;
  ImageHandle currentImage;
  ImageViewHandle currentImageView;
  mutable ImageLayout layout{ImageLayout::Undefined};
  void create(const Desc& desc, void* context) { Resolve(desc, context); }
  void destroy(const Desc&, void*) {}
  void preRead(const Desc& desc, uint32_t, void* context) { Resolve(desc, context); }
  void preWrite(const Desc& desc, uint32_t, void* context) {
    Resolve(desc, context);
    if (!currentImage)
      return;
    auto& execution = *static_cast<RenderGraphExecuteContext*>(context);
    TransitionImage(*execution.commandList, currentImage, layout, ImageLayout::ColorAttachment);
    if (written)
      execution.afterSubmit.push_back(written);
  }

  void Resolve(const Desc&, void*);
};
using ImportedWindowView = ImportedOutputImage;

/* struct ImportedRenderGraphBuffer {
    using Desc = GraphBufferDesc;

    BufferHandle handle;
    void create(const Desc&, void*) {}
    void destroy(const Desc&, void*) {}
    void preRead(const Desc&, std::uint32_t, void*) {}
    void preWrite(const Desc&, std::uint32_t, void*) {}
}; */

class RenderGraph final {
public:
  struct ResourceInfo {
    RenderGraphResource handle;
    RenderGraphResource resource;
    std::string name;
    std::uint32_t version{1};
    bool imported{};
    bool hidden{};
  };
  struct PassInfo {
    std::size_t id;
    std::string name;
    std::vector<RenderGraphResource> creates, reads, writes;
    bool hidden{};
  };
  struct InspectionData {
    std::vector<PassInfo> passes;
    std::vector<ResourceInfo> resources;
  };
  class InspectionScope {
    friend class RenderGraph;
    explicit InspectionScope(RenderGraph& graph)
        : m_graph(graph), m_previous(graph.m_hiddenFromInspector) {
      graph.m_hiddenFromInspector = true;
    }
  public:
    ~InspectionScope() { m_graph.m_hiddenFromInspector = m_previous; }
    InspectionScope(const InspectionScope&) = delete;
    InspectionScope& operator=(const InspectionScope&) = delete;
  private:
    RenderGraph& m_graph;
    bool m_previous;
  };
  // Scope only affects inspection metadata, never graph dependencies/execution.
  [[nodiscard]] InspectionScope HideFromInspector() { return InspectionScope(*this); }
  [[nodiscard]] RenderGraphResource LatestVersion(RenderGraphResource) const;
  [[nodiscard]] InspectionData GetInspectionData(bool includeHidden = false) const;

  class Builder final {
    friend class RenderGraph;

  public:
    template <typename ResourceType>
    [[nodiscard]] RenderGraphResource
    Create(std::string_view name, const typename ResourceType::Desc &desc) {
      return m_graph.RecordCreate(m_pass,
          m_builder.create<ResourceType>(m_graph.KeepName(name), desc), name);
    }

    RenderGraphResource Read(RenderGraphResource resource,uint32_t flags = 0) {
      const auto result = m_builder.read(resource, flags);
      m_graph.RecordRead(m_pass, result);
      return result;
    }

    [[nodiscard]] RenderGraphResource Write(RenderGraphResource resource, uint32_t flags = 0) {
      return m_graph.RecordWrite(m_pass, resource, m_builder.write(resource, flags));
    }

    Builder &SetSideEffect() {
      m_builder.setSideEffect();
      return *this;
    }

  private:
    explicit Builder(RenderGraph &graph, FrameGraph::Builder &builder, std::size_t pass)
        : m_graph(graph), m_builder(builder), m_pass(pass) {}
    RenderGraph &m_graph;
    FrameGraph::Builder &m_builder;
    std::size_t m_pass;
  };

  RenderGraph();
  // Complete outstanding executions before graph rebuild or destruction.
  void Drain();
  ~RenderGraph();
  RenderGraph(const RenderGraph &) = delete;
  RenderGraph &operator=(const RenderGraph &) = delete;
  RenderGraph(RenderGraph &&) noexcept;
  RenderGraph &operator=(RenderGraph &&) noexcept;

  template <typename Data = FrameGraph::NoData, typename Setup,
            typename Execute>
    requires(
        std::is_invocable_v<Setup, Builder &, Data &> &&
        std::is_invocable_v<Execute, const Data &, FrameGraphPassResources &,
                            RenderGraphExecutePassContext &>)
  const Data &AddPass(std::string_view name, Setup &&setup, Execute &&execute) {
    if (m_compiled)
      throw std::logic_error("Cannot add render passes after compilation");
    const auto pass = m_passInfo.size();
    m_passInfo.push_back({pass, std::string(name), {}, {}, {}, m_hiddenFromInspector});
    return m_graph->addCallbackPass<Data>(
        KeepName(name),
        [this, pass, setup = std::forward<Setup>(setup)](
            FrameGraph::Builder& builder, Data& data) mutable
        {
          Builder lighthouseBuilder(*this, builder, pass);
          setup(lighthouseBuilder, data);
        },
        [execute = std::forward<Execute>(execute), name = std::string(name)](
            const Data& data, FrameGraphPassResources& resources,
            void* context) mutable
        {
          RenderGraphExecuteContext *executeContext =
              static_cast<RenderGraphExecuteContext *>(context);
          assert(executeContext);
          RenderGraphExecutePassContext executePassContext{
              .commandList = executeContext->commandList.get(),
              .retirements = &executeContext->retirements,
              .afterSubmit = {}};
          executePassContext.commandList->PushDebugGroup(name);
          try
          {
            execute(data, resources, executePassContext);
          }
          catch (...)
          {
            executePassContext.commandList->PopDebugGroup();
            throw;
          }
          executePassContext.commandList->PopDebugGroup();
          executeContext->waits.insert(executeContext->waits.end(),
              executePassContext.waits.begin(), executePassContext.waits.end());
          executeContext->signals.insert(executeContext->signals.end(),
              executePassContext.signals.begin(), executePassContext.signals.end());
          if (executePassContext.afterSubmit)
            executeContext->afterSubmit.push_back(
                std::move(executePassContext.afterSubmit));
        });
  }

  template <typename ResourceType>
  [[nodiscard]] RenderGraphResource
  Import(std::string_view name, const typename ResourceType::Desc &desc,
         ResourceType resource) {
    if (m_compiled)
      throw std::logic_error(
          "Cannot import render graph resources after compilation");
    return TrackResource(m_graph->import<ResourceType>(
        KeepName(name), desc, std::move(resource)), name, true);
  }

  void Compile();
  void Execute(RenderGraphComposer *device, IRenderGraphAllocator *allocator);
  void Clear();
  // Latest handle per resource, including imports, in first-declaration order.
  [[nodiscard]] const std::vector<RenderGraphResource>& GetResourceNodes() const noexcept {
    return m_resourceNodes;
  }
  template <typename T>
  [[nodiscard]] const typename T::Desc &
  getDescriptor(RenderGraphResource id) const {
    return m_graph->getDescriptor<T>(id);
  }
  std::string Dot() const {
    if (!m_graph)
      return "";
    std::stringstream ss;
    ss << *m_graph;
    return ss.str();
  }
  FrameGraphBlackboard &Blackboard() noexcept { return m_blackboard; }
  const FrameGraphBlackboard &Blackboard() const noexcept {
    return m_blackboard;
  }

private:
  struct ExecutionState;
  std::unique_ptr<ExecutionState> m_execution;

  static void AddUnique(std::vector<RenderGraphResource>& handles, RenderGraphResource handle);
  RenderGraphResource RecordCreate(std::size_t pass, RenderGraphResource handle, std::string_view name);
  void RecordRead(std::size_t pass, RenderGraphResource handle);
  RenderGraphResource RecordWrite(std::size_t pass, RenderGraphResource previous, RenderGraphResource written);
  RenderGraphResource TrackResource(RenderGraphResource handle, std::string_view name, bool imported);
  std::vector<PassInfo> m_passInfo;
  std::vector<ResourceInfo> m_resourceInfo;
  bool m_hiddenFromInspector{};
  std::vector<RenderGraphResource> m_resourceNodes;
  std::string_view KeepName(std::string_view name) {
    auto &owned = m_names.emplace_back(std::make_unique<std::string>(name));
    return *owned;
  }
  std::vector<std::unique_ptr<std::string>> m_names;
  std::unique_ptr<FrameGraph> m_graph;
  FrameGraphBlackboard m_blackboard;
  bool m_compiled{};
};

} // namespace Lighthouse
