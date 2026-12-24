// Graph validation and compilation (control thread only).

#include "hep/engine/compiled_graph.hpp"
#include "hep/dsp/gain.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace hep {
namespace {

// A node's prepare() failed: reported on that node instead of escaping compileGraph.
struct PrepareFailure : std::runtime_error {
    PrepareFailure(std::string where, const std::string& message) : std::runtime_error(message), path(std::move(where)) {}
    std::string path;
};


constexpr double kMinConnectionGainDb = -120.0;
constexpr double kMaxConnectionGainDb = 24.0;

using Severity = Diagnostic::Severity;

bool isValidNodeId(const std::string& id) {
    if (id.empty() || id.size() > 64 || id == "in" || id == "out") {
        return false;
    }
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
               c == '-' || c == '.';
    });
}

// A connection endpoint resolved to indices. node == -1 means graph I/O.
struct ResolvedEndpoint {
    int node = -1;
    std::uint32_t port = 0;
};

struct ResolvedConnection {
    ResolvedEndpoint from;
    ResolvedEndpoint to;
    float gain = 1.0f;
};

// Everything validate() learns, reused by the builder.
// A parameter that follows a node's level. Indices into desc.nodes.
struct ResolvedSidechain {
    std::uint32_t target = 0;
    std::uint32_t source = 0;
    std::uint32_t param = 0;
    SidechainMap map;
};

struct Validated {
    std::vector<std::unique_ptr<Node>> nodes; // same order as desc.nodes
    std::vector<ResolvedConnection> connections;
    std::vector<ResolvedSidechain> sidechains;
    std::vector<std::uint32_t> topoOrder; // indices into nodes
};

class Validator {
public:
    Validator(const GraphDesc& desc, const NodeRegistry& registry, const AssetResolver* assets)
        : desc_(desc), registry_(registry), assets_(assets) {}

    std::vector<Diagnostic> run(Validated& out) {
        checkIo();
        createNodes(out);
        resolveSidechains(out);
        resolveConnections(out);
        if (errors_.empty()) {
            sortTopologically(out);
        }
        return std::move(errors_);
    }

private:
    void error(std::string path, std::string message) {
        errors_.push_back({Severity::Error, std::move(path), std::move(message)});
    }

    void checkIo() {
        if (desc_.numInputs > kMaxGraphPorts) {
            error("/io/inputs", "at most " + std::to_string(kMaxGraphPorts) + " inputs are supported");
        }
        if (desc_.numOutputs == 0 || desc_.numOutputs > kMaxGraphPorts) {
            error("/io/outputs", "outputs must be between 1 and " + std::to_string(kMaxGraphPorts));
        }
        if (desc_.nodes.size() > kMaxGraphNodes) {
            error("/nodes", "at most " + std::to_string(kMaxGraphNodes) + " nodes are supported");
        }
        if (desc_.connections.size() > kMaxGraphConnections) {
            error("/connections", "at most " + std::to_string(kMaxGraphConnections) + " connections are supported");
        }
    }

    void createNodes(Validated& out) {
        out.nodes.resize(desc_.nodes.size());
        for (std::size_t i = 0; i < desc_.nodes.size(); ++i) {
            const NodeSpec& spec = desc_.nodes[i];
            const std::string path = "/nodes/" + std::to_string(i);
            if (!isValidNodeId(spec.id)) {
                error(path + "/id", "invalid node id '" + spec.id + "' (1-64 chars [A-Za-z0-9_.-], not 'in'/'out')");
            } else if (!indexById_.emplace(spec.id, static_cast<int>(i)).second) {
                error(path + "/id", "duplicate node id '" + spec.id + "'");
            }
            if (!registry_.contains(spec.type)) {
                error(path + "/type", "unknown node type '" + spec.type + "'");
                continue;
            }
            out.nodes[i] = createNode(spec, path);
            if (out.nodes[i]) checkParams(spec, out.nodes[i]->descriptor(), path);
        }
    }

    // A bare instance (config only) gives the descriptor: the channels to run
    // on and the asset slots. The node is then built once more only when the
    // channels or the assets differ, so a heavy asset (a NAM model) loads once.
    std::unique_ptr<Node> createNode(const NodeSpec& spec, const std::string& path) {
        std::unique_ptr<Node> bare;
        try {
            bare = registry_.create(spec.type, spec.config);
        } catch (const std::invalid_argument& e) {
            error(path + "/config", e.what());
            return nullptr;
        }
        const NodeConfig config = inferChannels(spec, bare->descriptor());
        NodeAssets assets;
        if (!resolveAssets(spec, bare->descriptor(), path, assets)) return nullptr;
        if (assets.empty() && config == spec.config) return bare;
        try {
            return registry_.create(spec.type, config, assets);
        } catch (const std::invalid_argument& e) {
            error(path + (assets.empty() ? "/config" : "/assets"), e.what());
            return nullptr;
        }
    }

    // A mono-input node that can run on two channels takes them when a
    // connection feeds its right input (port 1): the wiring says mono or
    // stereo, no config needed. An explicit "channels" config still wins.
    NodeConfig inferChannels(const NodeSpec& spec, const NodeDescriptor& d) const {
        if (spec.config.contains(kChannelsKey) || !feedsRightInput(spec.id)) return spec.config;
        if (d.numInputs != 1 || d.maxChannels < 2) return spec.config;
        NodeConfig stereo = spec.config;
        stereo[std::string(kChannelsKey)] = 2.0;
        return stereo;
    }

    // Every asset of the spec must name a slot of the type, be a valid id, be
    // known to the resolver and be of the slot's kind.
    bool resolveAssets(const NodeSpec& spec, const NodeDescriptor& d, const std::string& path, NodeAssets& out) {
        bool ok = true;
        for (const auto& [slotId, assetId] : spec.assets) {
            const std::string apath = path + "/assets/" + slotId;
            const auto slot = std::find_if(d.assets.begin(), d.assets.end(), [&](const auto& s) { return s.id == slotId; });
            AssetRef asset;
            if (slot == d.assets.end()) {
                error(apath, "node type '" + d.typeId + "' has no asset slot '" + slotId + "'");
            } else if (!isValidAssetId(assetId)) {
                error(apath, "invalid asset id '" + assetId + "' (expected sha256:<64 lower-case hex>)");
            } else if (assets_ == nullptr) {
                error(apath, "no asset store: cannot load '" + assetId + "'");
            } else if (!(asset = assets_->find(assetId))) {
                error(apath, "asset '" + assetId + "' not found");
            } else if (asset->kind != slot->kind) {
                error(apath, "asset '" + assetId + "' is " + std::string(assetKindName(asset->kind)) + ", slot needs " +
                                 std::string(assetKindName(slot->kind)));
            } else {
                out.emplace(slotId, std::move(asset));
                continue;
            }
            ok = false;
        }
        return ok;
    }

    bool feedsRightInput(const std::string& nodeId) const {
        return std::any_of(desc_.connections.begin(), desc_.connections.end(), [&](const Connection& c) {
            return c.to.kind == Endpoint::Kind::Node && c.to.nodeId == nodeId && c.to.port == 1;
        });
    }

    static constexpr std::string_view kChannelsKey = "channels";

    void checkParams(const NodeSpec& spec, const NodeDescriptor& d, const std::string& path) {
        for (const auto& [paramId, value] : spec.params) {
            const std::string ppath = path + "/params/" + paramId;
            const auto index = d.findParam(paramId);
            if (!index) {
                error(ppath, "node type '" + d.typeId + "' has no parameter '" + paramId + "'");
            } else if (!std::isfinite(value) || !d.params[*index].contains(value)) {
                const ParamDescriptor& p = d.params[*index];
                error(ppath, "value out of range [" + std::to_string(p.minValue) + ", " +
                                 std::to_string(p.maxValue) + "]");
            }
        }
    }

    // Each route: a parameter that can follow, a usable map, an existing source.
    void resolveSidechains(Validated& out) {
        std::size_t total = 0;
        for (std::size_t i = 0; i < desc_.nodes.size(); ++i) {
            total += desc_.nodes[i].sidechains.size();
            if (!out.nodes[i]) continue; // already reported
            for (const auto& [paramId, sc] : desc_.nodes[i].sidechains) {
                const std::string path = "/nodes/" + std::to_string(i) + "/sidechain/" + paramId;
                if (auto r = resolveSidechain(out.nodes[i]->descriptor(), paramId, sc, path)) {
                    r->target = static_cast<std::uint32_t>(i);
                    out.sidechains.push_back(*r);
                }
            }
        }
        if (total > kMaxSidechains) {
            error("/nodes", "at most " + std::to_string(kMaxSidechains) + " sidechains are supported");
        }
    }

    std::optional<ResolvedSidechain> resolveSidechain(const NodeDescriptor& d, const std::string& paramId,
                                                      const SidechainSpec& sc, const std::string& path) {
        const auto param = d.findParam(paramId);
        if (!param) {
            error(path, "node type '" + d.typeId + "' has no parameter '" + paramId + "'");
            return std::nullopt;
        }
        if (!canSidechain(d.params[*param])) {
            error(path, "parameter '" + paramId + "' cannot follow a sidechain");
            return std::nullopt;
        }
        if (const std::string why = checkSidechainMap(sc.map); !why.empty()) {
            error(path, why);
            return std::nullopt;
        }
        const auto source = indexById_.find(sc.source);
        if (source == indexById_.end()) {
            error(path + "/source", "unknown node '" + sc.source + "'");
            return std::nullopt;
        }
        return ResolvedSidechain{0, static_cast<std::uint32_t>(source->second), *param, sc.map};
    }

    // Returns false (and records an error) if the endpoint is invalid.
    bool resolve(const Endpoint& ep, bool isSource, const Validated& v, const std::string& path,
                 ResolvedEndpoint& out) {
        using Kind = Endpoint::Kind;
        if (ep.kind == Kind::GraphInput || ep.kind == Kind::GraphOutput) {
            const bool expected = isSource ? ep.kind == Kind::GraphInput : ep.kind == Kind::GraphOutput;
            if (!expected) {
                error(path, isSource ? "a connection cannot start from a graph output"
                                     : "a connection cannot end at a graph input");
                return false;
            }
            const std::uint32_t limit = isSource ? desc_.numInputs : desc_.numOutputs;
            if (ep.port >= limit) {
                error(path, "graph port " + std::to_string(ep.port) + " out of range (" + std::to_string(limit) +
                                " available)");
                return false;
            }
            out = {-1, ep.port};
            return true;
        }
        const auto it = indexById_.find(ep.nodeId);
        if (it == indexById_.end()) {
            error(path, "unknown node '" + ep.nodeId + "'");
            return false;
        }
        const auto& node = v.nodes[static_cast<std::size_t>(it->second)];
        if (!node) {
            return false; // already reported while creating the node
        }
        const std::uint32_t limit = isSource ? node->descriptor().numOutputs : node->descriptor().numInputs;
        if (ep.port >= limit) {
            error(path, "node '" + ep.nodeId + "' has " + std::to_string(limit) + (isSource ? " outputs" : " inputs"));
            return false;
        }
        out = {it->second, ep.port};
        return true;
    }

    void resolveConnections(Validated& out) {
        for (std::size_t i = 0; i < desc_.connections.size(); ++i) {
            const Connection& c = desc_.connections[i];
            const std::string path = "/connections/" + std::to_string(i);
            ResolvedConnection rc;
            const bool fromOk = resolve(c.from, true, out, path + "/from", rc.from);
            const bool toOk = resolve(c.to, false, out, path + "/to", rc.to);
            if (!std::isfinite(c.gainDb) || c.gainDb < kMinConnectionGainDb || c.gainDb > kMaxConnectionGainDb) {
                error(path + "/gainDb", "gain must be between -120 and +24 dB");
                continue;
            }
            if (fromOk && toOk) {
                rc.gain = static_cast<float>(dsp::dbToGain(c.gainDb));
                out.connections.push_back(rc);
            }
        }
    }

    // Kahn's algorithm, stable with respect to declaration order. Feedback is
    // forbidden by default (spec §4): a cycle is an error.
    void sortTopologically(Validated& v) {
        const std::size_t n = v.nodes.size();
        std::vector<std::vector<std::uint32_t>> successors(n);
        std::vector<std::uint32_t> indegree(n, 0);
        for (const auto& c : v.connections) {
            if (c.from.node >= 0 && c.to.node >= 0) {
                successors[static_cast<std::size_t>(c.from.node)].push_back(static_cast<std::uint32_t>(c.to.node));
                ++indegree[static_cast<std::size_t>(c.to.node)];
            }
        }
        std::vector<bool> done(n, false);
        while (v.topoOrder.size() < n) {
            bool progressed = false;
            for (std::uint32_t i = 0; i < n; ++i) {
                if (done[i] || indegree[i] != 0) {
                    continue;
                }
                done[i] = true;
                progressed = true;
                v.topoOrder.push_back(i);
                for (std::uint32_t s : successors[i]) {
                    --indegree[s];
                }
            }
            if (!progressed) {
                reportCycle(done);
                return;
            }
        }
    }

    void reportCycle(const std::vector<bool>& done) {
        std::string ids;
        for (std::size_t i = 0; i < done.size(); ++i) {
            if (!done[i]) {
                ids += (ids.empty() ? "" : ", ") + desc_.nodes[i].id;
            }
        }
        error("/connections", "feedback loop detected between nodes: " + ids);
    }

    const GraphDesc& desc_;
    const NodeRegistry& registry_;
    const AssetResolver* assets_;
    std::map<std::string, int, std::less<>> indexById_;
    std::vector<Diagnostic> errors_;
};

} // namespace

// Friend of CompiledGraph: lays out buffers and mix plans.
struct GraphBuilder {
    static std::unique_ptr<CompiledGraph> build(const GraphDesc& desc, Validated& v, const PrepareSpec& spec,
                                                std::vector<Diagnostic>& warnings) {
        auto g = std::unique_ptr<CompiledGraph>(new CompiledGraph());
        g->numInputs_ = desc.numInputs;
        g->numOutputs_ = desc.numOutputs;
        g->maxBlockFrames_ = spec.maxBlockFrames;
        g->tempoBpm_ = std::clamp(desc.tempoBpm, kMinTempoBpm, kMaxTempoBpm);
        g->sampleRate_ = spec.sampleRate;
        g->bypassStep_ = static_cast<float>(1.0 / std::max(1.0, kBypassFadeMs * 0.001 * spec.sampleRate));

        // Buffers: [0] silence, [1..numInputs] graph inputs, then node outputs.
        std::uint32_t nextBuffer = 1 + desc.numInputs;
        std::vector<std::uint32_t> outputBase(v.nodes.size(), 0);
        std::uint32_t maxIn = 0;
        std::uint32_t maxOut = 0;
        for (std::uint32_t idx : v.topoOrder) {
            const NodeDescriptor& d = v.nodes[idx]->descriptor();
            outputBase[idx] = nextBuffer;
            nextBuffer += d.numOutputs;
            maxIn = std::max(maxIn, d.numInputs);
            maxOut = std::max(maxOut, d.numOutputs);
        }

        auto bufferOf = [&](const ResolvedEndpoint& from) {
            return from.node < 0 ? g->firstGraphInputBuffer_ + from.port
                                 : outputBase[static_cast<std::size_t>(from.node)] + from.port;
        };
        std::vector<std::uint32_t> bufferLatency(nextBuffer, 0);

        // Builds the plan for one destination and returns its latency.
        auto makePlan = [&](int node, std::uint32_t port, const std::string& where,
                            CompiledGraph::InputPlan& plan) -> std::uint32_t {
            plan.firstSource = static_cast<std::uint32_t>(g->sources_.size());
            std::uint32_t minLat = UINT32_MAX;
            std::uint32_t maxLat = 0;
            for (const auto& c : v.connections) {
                if (c.to.node != node || c.to.port != port) {
                    continue;
                }
                const std::uint32_t buf = bufferOf(c.from);
                g->sources_.push_back({buf, c.gain});
                minLat = std::min(minLat, bufferLatency[buf]);
                maxLat = std::max(maxLat, bufferLatency[buf]);
            }
            plan.numSources = static_cast<std::uint32_t>(g->sources_.size()) - plan.firstSource;
            plan.direct = plan.numSources == 0 ||
                          (plan.numSources == 1 && g->sources_[plan.firstSource].gain == 1.0f);
            if (!plan.direct) {
                plan.scratchBuffer = nextBuffer++;
            }
            if (plan.numSources > 1 && minLat != maxLat) {
                warnings.push_back({Diagnostic::Severity::Warning, where,
                                    "paths with different latency (" + std::to_string(minLat) + " vs " +
                                        std::to_string(maxLat) +
                                        " samples) are summed here; latency compensation is not implemented yet"});
            }
            return maxLat;
        };

        for (std::uint32_t idx : v.topoOrder) {
            const NodeSpec& ns = desc.nodes[idx];
            Node& node = *v.nodes[idx];
            const NodeDescriptor& d = node.descriptor();
            CompiledGraph::NodeSlot slot;
            slot.id = ns.id;
            slot.bypassed = ns.bypass;
            slot.dry = ns.bypass ? 1.0f : 0.0f;
            slot.numInputs = d.numInputs;
            slot.numOutputs = d.numOutputs;
            slot.firstInputPlan = static_cast<std::uint32_t>(g->inputPlans_.size());
            slot.firstOutputBuffer = outputBase[idx];
            std::uint32_t inLatency = 0;
            for (std::uint32_t p = 0; p < d.numInputs; ++p) {
                CompiledGraph::InputPlan plan;
                inLatency = std::max(inLatency, makePlan(static_cast<int>(idx), p,
                                                         "/nodes/" + std::to_string(idx) + " input " +
                                                             std::to_string(p),
                                                         plan));
                g->inputPlans_.push_back(plan);
            }
            try {
                prepareNode(node, ns, spec);
            } catch (const std::exception& e) { // e.g. a model that cannot run at this rate
                throw PrepareFailure("/nodes/" + std::to_string(idx), e.what());
            }
            for (std::uint32_t p = 0; p < d.numOutputs; ++p) {
                bufferLatency[outputBase[idx] + p] = inLatency + node.latencySamples();
            }
            slot.node = std::move(v.nodes[idx]);
            g->nodes_.push_back(std::move(slot));
        }

        for (std::uint32_t o = 0; o < desc.numOutputs; ++o) {
            CompiledGraph::InputPlan plan;
            g->latencySamples_ =
                std::max(g->latencySamples_, makePlan(-1, o, "graph output " + std::to_string(o), plan));
            g->outputPlans_.push_back(plan);
        }

        addSidechains(*g, v);
        g->telemetry_ = std::make_unique<NodeTelemetry[]>(g->nodes_.size());
        g->storage_.assign(static_cast<std::size_t>(nextBuffer) * spec.maxBlockFrames, 0.0f);
        g->readPtrs_.resize(nextBuffer);
        for (std::uint32_t b = 0; b < nextBuffer; ++b) {
            g->readPtrs_[b] = g->buffer(b);
        }
        g->nodeInPtrs_.assign(std::max<std::uint32_t>(maxIn, 1), nullptr);
        g->nodeOutPtrs_.assign(std::max<std::uint32_t>(maxOut, 1), nullptr);
        return g;
    }

    // Routes grouped by target slot (topological order), sources flagged.
    static void addSidechains(CompiledGraph& g, const Validated& v) {
        std::vector<std::uint32_t> slotOf(v.topoOrder.size(), 0);
        for (std::uint32_t s = 0; s < v.topoOrder.size(); ++s) slotOf[v.topoOrder[s]] = s;
        g.peaks_.assign(g.nodes_.size(), 0.0f);
        g.isSource_.assign(g.nodes_.size(), 0);
        for (std::uint32_t s = 0; s < g.nodes_.size(); ++s) {
            CompiledGraph::NodeSlot& slot = g.nodes_[s];
            slot.firstRoute = static_cast<std::uint32_t>(g.routes_.size());
            for (const ResolvedSidechain& sc : v.sidechains) {
                if (slotOf[sc.target] != s) continue;
                g.routes_.push_back({slotOf[sc.source], sc.param, sc.map});
                g.isSource_[slotOf[sc.source]] = 1;
            }
            slot.numRoutes = static_cast<std::uint32_t>(g.routes_.size()) - slot.firstRoute;
        }
        g.routeValues_ = std::make_unique<std::atomic<float>[]>(std::max<std::size_t>(g.routes_.size(), 1));
    }

    static void prepareNode(Node& node, const NodeSpec& ns, const PrepareSpec& spec) {
        node.prepare(spec);
        const auto& params = node.descriptor().params;
        for (std::uint32_t p = 0; p < params.size(); ++p) {
            const auto it = ns.params.find(params[p].id);
            node.setParam(p, it != ns.params.end() ? it->second : params[p].defaultValue);
        }
        node.reset(); // start at the requested values, no ramp from defaults
    }
};

CompileResult compileGraph(const GraphDesc& desc, const NodeRegistry& registry, const PrepareSpec& spec,
                           const AssetResolver* assets) {
    CompileResult result;
    if (spec.sampleRate <= 0.0 || !std::isfinite(spec.sampleRate) || spec.maxBlockFrames == 0) {
        result.errors.push_back({Severity::Error, "/", "invalid PrepareSpec (sample rate and block size must be > 0)"});
        return result;
    }
    Validated validated;
    result.errors = Validator(desc, registry, assets).run(validated);
    if (!result.errors.empty()) {
        return result;
    }
    try {
        result.graph = GraphBuilder::build(desc, validated, spec, result.warnings);
    } catch (const PrepareFailure& f) {
        result.errors.push_back({Severity::Error, f.path, f.what()});
    }
    return result;
}

} // namespace hep
