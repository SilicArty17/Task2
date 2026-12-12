#include "graph.hpp"

#include <algorithm>
#include <charconv>
#include <functional>
#include <iostream>
#include <limits>
#include <queue>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace graph_hw {

namespace {

bool parse_non_negative_int64(std::string_view token, int64_t& out_value) {
    if (token.empty()) {
        return false;
    }
    for (char c : token) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), out_value);
    return ec == std::errc{} && ptr == token.data() + token.size();
}

std::vector<std::string_view> split_whitespace_tokens(std::string_view line) {
    std::vector<std::string_view> tokens;
    size_t i = 0;
    const size_t n = line.size();
    while (i < n) {
        while (i < n && (line[i] == ' ' || line[i] == '\t')) {
            ++i;
        }
        if (i >= n) {
            break;
        }
        size_t start = i;
        while (i < n && line[i] != ' ' && line[i] != '\t') {
            ++i;
        }
        tokens.push_back(line.substr(start, i - start));
    }
    return tokens;
}

} // namespace

std::string Graph::node_name(uint32_t u) const {
    if (u == start_node) {
        return "Start";
    }
    if (u == end_node) {
        return "End";
    }
    return "Node" + std::to_string(external_ids[u]);
}

// Step 1: Parse adjacency lists and map arbitrary external IDs to dense canonical indices.
// Idea & Correctness:
//   First pass collects unique node IDs and deduplicated raw edges while validating
//   each token in O(1) amortized time. Sorting the unique external IDs assigns dense
//   indices 1..N in ascending ID order (with 0 reserved for Start and N+1 for End),
//   so internal index order coincides with the canonical tie-breaking and output order.
ParseResult parse_graph(std::istream& in, std::ostream& err_out) {
    std::unordered_set<int64_t> all_nodes;
    std::unordered_set<int64_t> defined_sources;
    std::unordered_map<int64_t, std::vector<int64_t>> raw_adj;
    std::unordered_map<int64_t, std::unordered_set<int64_t>> seen_edges;

    std::string line;
    size_t line_num = 0;
    while (std::getline(in, line)) {
        ++line_num;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        std::vector<std::string_view> tokens = split_whitespace_tokens(line);
        if (tokens.empty()) {
            continue;
        }

        int64_t src_id = 0;
        if (!parse_non_negative_int64(tokens[0], src_id)) {
            return {std::nullopt,
                    "Error on line " + std::to_string(line_num) +
                        ": invalid integer token '" + std::string(tokens[0]) + "'"};
        }

        all_nodes.insert(src_id);
        if (!defined_sources.insert(src_id).second) {
            err_out << "Warning: line " << line_num << ": node " << src_id
                    << " appears on multiple lines; merging adjacency lists\n";
        }

        auto& src_seen = seen_edges[src_id];
        auto& src_list = raw_adj[src_id];

        for (size_t i = 1; i < tokens.size(); ++i) {
            int64_t dst_id = 0;
            if (!parse_non_negative_int64(tokens[i], dst_id)) {
                return {std::nullopt,
                        "Error on line " + std::to_string(line_num) +
                            ": invalid integer token '" + std::string(tokens[i]) + "'"};
            }
            all_nodes.insert(dst_id);
            if (!src_seen.insert(dst_id).second) {
                err_out << "Warning: line " << line_num << ": duplicate edge "
                        << src_id << " -> " << dst_id << " ignored\n";
            } else {
                src_list.push_back(dst_id);
            }
        }
    }

    if (all_nodes.empty()) {
        return {std::nullopt, "Error: empty input (no nodes found)"};
    }

    std::vector<int64_t> sorted_ids(all_nodes.begin(), all_nodes.end());
    std::sort(sorted_ids.begin(), sorted_ids.end());

    const uint32_t n = static_cast<uint32_t>(sorted_ids.size());
    const uint32_t total_nodes = n + 2;

    Graph g;
    g.start_node = 0;
    g.end_node = n + 1;
    g.external_ids.assign(total_nodes, 0);
    g.adj.assign(total_nodes, {});
    g.rev_adj.assign(total_nodes, {});

    std::unordered_map<int64_t, uint32_t> id_to_idx;
    id_to_idx.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t internal_idx = i + 1;
        g.external_ids[internal_idx] = sorted_ids[i];
        id_to_idx[sorted_ids[i]] = internal_idx;
    }

    for (const auto& [src_id, dst_list] : raw_adj) {
        const uint32_t u = id_to_idx.at(src_id);
        for (int64_t dst_id : dst_list) {
            const uint32_t v = id_to_idx.at(dst_id);
            g.adj[u].push_back(v);
            g.rev_adj[v].push_back(u);
        }
    }

    for (uint32_t u = 1; u <= n; ++u) {
        std::sort(g.adj[u].begin(), g.adj[u].end());
        std::sort(g.rev_adj[u].begin(), g.rev_adj[u].end());
    }

    return {std::move(g), ""};
}

// Step 2: Connect Start (0) and End (N + 1) to unify all subgraphs.
// Idea & Correctness:
//   Every original node u in 1..N with no incoming edges gets Start -> u,
//   and every original node with no outgoing edges gets u -> End.
//   An isolated node satisfies both conditions and gets both edges.
//   In a finite acyclic graph, every node has a backward path to a source
//   and a forward path to a sink, so every node becomes reachable from Start
//   and can reach End.
void add_start_and_end(Graph& g) {
    const uint32_t n = g.end_node - 1;
    for (uint32_t u = 1; u <= n; ++u) {
        const bool no_preds = g.rev_adj[u].empty();
        const bool no_succs = g.adj[u].empty();
        if (no_preds) {
            g.adj[g.start_node].push_back(u);
            g.rev_adj[u].push_back(g.start_node);
        }
        if (no_succs) {
            g.adj[u].push_back(g.end_node);
            g.rev_adj[g.end_node].push_back(u);
        }
    }
}

// Step 3: Iterative 3-color DFS cycle detection across all original nodes (1..N).
// Idea & Correctness:
//   Nodes are colored White (0: unvisited), Gray (1: on current DFS path), or
//   Black (2: fully explored). A directed graph contains a cycle if and only if
//   DFS encounters an edge u -> v where v is Gray. Because the explicit DFS stack
//   stores the exact active path of Gray nodes, slicing the stack from v to u
//   and appending v reconstructs a valid simple cycle. Starting the outer loop
//   from every node 1..N guarantees detection even in source-less pure-cycle components.
std::vector<int64_t> find_cycle(const Graph& g) {
    const uint32_t n = g.end_node - 1;
    std::vector<uint8_t> color(g.num_nodes(), 0);

    struct Frame {
        uint32_t u;
        size_t edge_idx;
    };
    std::vector<Frame> stack;

    for (uint32_t start = 1; start <= n; ++start) {
        if (color[start] != 0) {
            continue;
        }

        color[start] = 1;
        stack.push_back({start, 0});

        while (!stack.empty()) {
            Frame& top = stack.back();
            const uint32_t u = top.u;

            if (top.edge_idx < g.adj[u].size()) {
                const uint32_t v = g.adj[u][top.edge_idx];
                ++top.edge_idx;

                if (v == g.start_node || v == g.end_node) {
                    continue;
                }

                if (color[v] == 1) {
                    std::vector<int64_t> cycle;
                    bool in_cycle = false;
                    for (const Frame& frame : stack) {
                        if (frame.u == v) {
                            in_cycle = true;
                        }
                        if (in_cycle) {
                            cycle.push_back(g.external_ids[frame.u]);
                        }
                    }
                    cycle.push_back(g.external_ids[v]);
                    return cycle;
                }

                if (color[v] == 0) {
                    color[v] = 1;
                    stack.push_back({v, 0});
                }
            } else {
                color[u] = 2;
                stack.pop_back();
            }
        }
    }

    return {};
}

// Step 4: Deterministic topological sort via Kahn's algorithm.
// Idea & Correctness:
//   Kahn's algorithm repeatedly extracts a node with in-degree 0 and decrements
//   the in-degrees of its successors. Using a min-heap keyed by the canonical
//   internal index (where 0 = Start, 1..N are ordered by ascending external ID,
//   and N+1 = End) breaks ties deterministically by picking the smallest ID first.
std::vector<uint32_t> topological_sort(const Graph& g) {
    const uint32_t total = g.num_nodes();
    std::vector<uint32_t> in_degree(total, 0);
    for (uint32_t u = 0; u < total; ++u) {
        in_degree[u] = static_cast<uint32_t>(g.rev_adj[u].size());
    }

    std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<uint32_t>> ready;
    for (uint32_t u = 0; u < total; ++u) {
        if (in_degree[u] == 0) {
            ready.push(u);
        }
    }

    std::vector<uint32_t> order;
    order.reserve(total);
    while (!ready.empty()) {
        const uint32_t u = ready.top();
        ready.pop();
        order.push_back(u);

        for (uint32_t v : g.adj[u]) {
            if (--in_degree[v] == 0) {
                ready.push(v);
            }
        }
    }

    return order;
}

// Step 5 & 6: Cooper-Harvey-Kennedy dominator algorithm (single-pass on a DAG).
// Idea & Correctness:
//   A node d dominates u iff d lies on every path from root to u, which means
//   idom(u) is the Lowest Common Ancestor (LCA) in the dominator tree of all
//   predecessors of u. Because the graph is a DAG and nodes are processed in
//   topological order, every predecessor p of u has rank[p] < rank[u] and its
//   path to root in the dominator tree is already completely built. Furthermore,
//   every proper dominator of a node has a strictly smaller topological rank,
//   so advancing whichever pointer has the larger topological rank to its idom
//   finds the LCA in the dominator tree without needing a second iteration.
std::vector<uint32_t> compute_dominators(
    uint32_t num_nodes,
    uint32_t root,
    const std::vector<std::vector<uint32_t>>& preds,
    const std::vector<uint32_t>& topo_order) {
    constexpr uint32_t kUndefined = std::numeric_limits<uint32_t>::max();

    std::vector<uint32_t> rank(num_nodes, 0);
    for (uint32_t i = 0; i < num_nodes; ++i) {
        rank[topo_order[i]] = i;
    }

    std::vector<uint32_t> idom(num_nodes, kUndefined);
    idom[root] = root;

    auto intersect = [&](uint32_t b1, uint32_t b2) {
        while (b1 != b2) {
            while (rank[b1] > rank[b2]) {
                b1 = idom[b1];
            }
            while (rank[b2] > rank[b1]) {
                b2 = idom[b2];
            }
        }
        return b1;
    };

    for (uint32_t i = 0; i < num_nodes; ++i) {
        const uint32_t u = topo_order[i];
        if (u == root) {
            continue;
        }

        uint32_t new_idom = kUndefined;
        for (uint32_t p : preds[u]) {
            if (idom[p] == kUndefined) {
                continue;
            }
            if (new_idom == kUndefined) {
                new_idom = p;
            } else {
                new_idom = intersect(new_idom, p);
            }
        }
        idom[u] = new_idom;
    }

    return idom;
}

Graph build_dominator_tree_graph(
    const Graph& base_graph,
    uint32_t root,
    const std::vector<uint32_t>& idom) {
    const uint32_t total = base_graph.num_nodes();
    Graph tree;
    tree.start_node = base_graph.start_node;
    tree.end_node = base_graph.end_node;
    tree.external_ids = base_graph.external_ids;
    tree.adj.assign(total, {});
    tree.rev_adj.assign(total, {});

    for (uint32_t u = 0; u < total; ++u) {
        if (u == root || idom[u] >= total) {
            continue;
        }
        const uint32_t parent = idom[u];
        tree.adj[parent].push_back(u);
        tree.rev_adj[u].push_back(parent);
    }

    for (uint32_t u = 0; u < total; ++u) {
        std::sort(tree.adj[u].begin(), tree.adj[u].end());
        std::sort(tree.rev_adj[u].begin(), tree.rev_adj[u].end());
    }

    return tree;
}

void write_dot(const Graph& g, std::ostream& out) {
    out << "digraph G {\n";
    const uint32_t total = g.num_nodes();
    for (uint32_t u = 0; u < total; ++u) {
        out << "    " << g.node_name(u) << ";\n";
    }
    for (uint32_t u = 0; u < total; ++u) {
        for (uint32_t v : g.adj[u]) {
            out << "    " << g.node_name(u) << " -> " << g.node_name(v) << ";\n";
        }
    }
    out << "}\n";
}

} // namespace graph_hw
