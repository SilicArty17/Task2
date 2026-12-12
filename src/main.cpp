#include "graph.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

bool write_dot_file(const graph_hw::Graph& g, const std::filesystem::path& path) {
    std::ofstream out(path);
    if (!out.is_open()) {
        return false;
    }
    graph_hw::write_dot(g, out);
    out.flush();
    return out.good();
}

} // namespace

int main(int argc, char* argv[]) {
    std::string input_path;
    std::filesystem::path out_dir = ".";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--out-dir") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --out-dir\n";
                return 1;
            }
            out_dir = argv[++i];
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else if (input_path.empty()) {
            input_path = arg;
        } else {
            std::cerr << "Error: unexpected positional argument '" << arg << "'\n";
            return 1;
        }
    }

    if (input_path.empty()) {
        std::cerr << "Usage: " << (argc > 0 ? argv[0] : "graph")
                  << " <input.txt> [--out-dir DIR]\n";
        return 1;
    }

    std::ifstream in(input_path);
    if (!in.is_open()) {
        std::cerr << "Error: could not open input file '" << input_path << "'\n";
        return 1;
    }

    // Step 1: Build graph from adjacency lists.
    graph_hw::ParseResult parsed = graph_hw::parse_graph(in, std::cerr);
    if (!parsed.graph.has_value()) {
        std::cerr << parsed.error_message << "\n";
        return 1;
    }
    graph_hw::Graph g = std::move(*parsed.graph);

    // Step 2: Add Start and End nodes.
    graph_hw::add_start_and_end(g);

    // Step 3: Verify that the graph is acyclic (across all original nodes).
    std::vector<int64_t> cycle = graph_hw::find_cycle(g);
    if (!cycle.empty()) {
        std::cerr << "Cycle detected: ";
        for (size_t i = 0; i < cycle.size(); ++i) {
            if (i > 0) {
                std::cerr << " -> ";
            }
            std::cerr << cycle[i];
        }
        std::cerr << "\n";
        return 2;
    }

    // Step 4: Deterministic topological sort.
    std::vector<uint32_t> topo = graph_hw::topological_sort(g);

    // Step 5: Build dominator tree (rooted at Start).
    std::vector<uint32_t> idom = graph_hw::compute_dominators(
        g.num_nodes(), g.start_node, g.rev_adj, topo);
    graph_hw::Graph dom_tree =
        graph_hw::build_dominator_tree_graph(g, g.start_node, idom);

    // Step 6: Build postdominator tree (rooted at End, using reversed graph view).
    std::vector<uint32_t> rev_topo(topo.rbegin(), topo.rend());
    std::vector<uint32_t> ipdom = graph_hw::compute_dominators(
        g.num_nodes(), g.end_node, g.adj, rev_topo);
    graph_hw::Graph postdom_tree =
        graph_hw::build_dominator_tree_graph(g, g.end_node, ipdom);

    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        std::cerr << "Error: could not create output directory '" << out_dir.string()
                  << "': " << ec.message() << "\n";
        return 1;
    }

    if (!write_dot_file(g, out_dir / "graph.dot") ||
        !write_dot_file(dom_tree, out_dir / "dom.dot") ||
        !write_dot_file(postdom_tree, out_dir / "postdom.dot")) {
        std::cerr << "Error: failed to write DOT files to '" << out_dir.string() << "'\n";
        return 1;
    }

    for (size_t i = 0; i < topo.size(); ++i) {
        if (i > 0) {
            std::cout << ' ';
        }
        std::cout << g.node_name(topo[i]);
    }
    std::cout << '\n';

    return 0;
}
