#ifndef GRAPH_HPP
#define GRAPH_HPP

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>

namespace graph_hw {

// Internal representation of the directed graph using adjacency lists.
// Internal node indices are laid out canonically:
//   0         -> Start
//   1 .. N    -> Original nodes sorted by ascending external integer ID
//   N + 1     -> End
struct Graph {
    uint32_t start_node = 0;
    uint32_t end_node = 0;
    std::vector<int64_t> external_ids;          // Size N + 2; valid for 1..N
    std::vector<std::vector<uint32_t>> adj;     // Forward adjacency lists
    std::vector<std::vector<uint32_t>> rev_adj; // Reverse adjacency lists

    uint32_t num_nodes() const {
        return static_cast<uint32_t>(adj.size());
    }

    std::string node_name(uint32_t u) const;
};

struct ParseResult {
    std::optional<Graph> graph;
    std::string error_message;
};

// Step 1: Parse a directed graph from an input stream into adjacency lists.
// Emits warnings to `err_out` on duplicate node definitions or duplicate edges.
// Note: Start (0) and End (N + 1) slots are allocated, and Step 2 wires them.
ParseResult parse_graph(std::istream& in, std::ostream& err_out);

// Step 2: Connect Start to all nodes with in-degree 0, and all nodes with
// out-degree 0 to End. Rebuilds sorted forward and reverse adjacency lists.
void add_start_and_end(Graph& g);

// Step 3: Verify that the original graph (nodes 1..N) is acyclic using an
// iterative 3-color DFS from every node.
// Returns an empty vector if acyclic, or one cycle of external node IDs
// (with the start of the cycle repeated at the end, e.g. {3, 5, 3}).
std::vector<int64_t> find_cycle(const Graph& g);

// Step 4: Deterministic topological sort using Kahn's algorithm on the
// augmented graph (with Start and End), picking the smallest ID among ready nodes.
std::vector<uint32_t> topological_sort(const Graph& g);

// Step 5 & 6: Compute the immediate dominator array `idom` of size V for a DAG,
// given the root node, predecessor lists, and a topological ordering starting at `root`.
// For the root, `idom[root] == root`. For every other node `u`, `idom[u]` is its parent
// in the dominator tree.
// - For the dominator tree: pass `root = g.start_node`, `preds = g.rev_adj`, `topo`.
// - For the postdominator tree: pass `root = g.end_node`, `preds = g.adj`, `reversed(topo)`.
std::vector<uint32_t> compute_dominators(
    uint32_t num_nodes,
    uint32_t root,
    const std::vector<std::vector<uint32_t>>& preds,
    const std::vector<uint32_t>& topo_order);

// Convert an immediate dominator array into a Graph (tree with edges idom[v] -> v)
// sharing the same node numbering and names as `base_graph`.
Graph build_dominator_tree_graph(
    const Graph& base_graph,
    uint32_t root,
    const std::vector<uint32_t>& idom);

// Format a Graph in deterministic Graphviz DOT format (sorted nodes and edges).
void write_dot(const Graph& g, std::ostream& out);

} // namespace graph_hw

#endif // GRAPH_HPP
