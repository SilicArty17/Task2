#include "../src/graph.hpp"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace {

using graph_hw::Graph;

std::set<std::pair<std::string, std::string>> extract_edges(const Graph& g) {
    std::set<std::pair<std::string, std::string>> edges;
    for (uint32_t u = 0; u < g.num_nodes(); ++u) {
        for (uint32_t v : g.adj[u]) {
            edges.insert({g.node_name(u), g.node_name(v)});
        }
    }
    return edges;
}

// Brute-force immediate dominators built directly from the definition:
// Node `a` dominates node `b` iff removing `a` makes `b` unreachable from `root`.
std::vector<uint32_t> brute_force_dominators(
    uint32_t num_nodes,
    uint32_t root,
    const std::vector<std::vector<uint32_t>>& forward_adj) {
    auto reachable_without = [&](uint32_t removed) {
        std::vector<bool> vis(num_nodes, false);
        if (removed == root) {
            return vis;
        }
        std::vector<uint32_t> queue;
        vis[root] = true;
        queue.push_back(root);
        size_t head = 0;
        while (head < queue.size()) {
            uint32_t u = queue[head++];
            for (uint32_t v : forward_adj[u]) {
                if (v != removed && !vis[v]) {
                    vis[v] = true;
                    queue.push_back(v);
                }
            }
        }
        return vis;
    };

    // strict_dom[a][b] == true iff a != b and removing a disconnects b from root.
    std::vector<std::vector<bool>> strict_dom(num_nodes, std::vector<bool>(num_nodes, false));
    std::vector<uint32_t> dom_count(num_nodes, 0);
    for (uint32_t a = 0; a < num_nodes; ++a) {
        std::vector<bool> reach = reachable_without(a);
        for (uint32_t b = 0; b < num_nodes; ++b) {
            if (a != b && !reach[b]) {
                strict_dom[a][b] = true;
                ++dom_count[b];
            }
        }
    }

    // Among all strict dominators of `b`, idom(b) is the unique one dominated
    // by all other strict dominators of `b` (so its own strict_dom count is dom_count[b] - 1).
    std::vector<uint32_t> idom(num_nodes, root);
    idom[root] = root;
    for (uint32_t b = 0; b < num_nodes; ++b) {
        if (b == root) {
            continue;
        }
        uint32_t found = num_nodes;
        for (uint32_t a = 0; a < num_nodes; ++a) {
            if (strict_dom[a][b] && dom_count[a] + 1 == dom_count[b]) {
                found = a;
                break;
            }
        }
        assert(found < num_nodes);
        idom[b] = found;
    }
    return idom;
}

void test_golden_example() {
    std::istringstream in("3 5 7 2\n5 9\n7 9\n");
    std::ostringstream err;
    auto res = graph_hw::parse_graph(in, err);
    assert(res.graph.has_value());
    assert(err.str().empty());

    Graph g = std::move(*res.graph);
    graph_hw::add_start_and_end(g);
    assert(graph_hw::find_cycle(g).empty());

    std::vector<uint32_t> topo = graph_hw::topological_sort(g);
    std::ostringstream topo_str;
    for (size_t i = 0; i < topo.size(); ++i) {
        if (i > 0) {
            topo_str << ' ';
        }
        topo_str << g.node_name(topo[i]);
    }
    assert(topo_str.str() == "Start Node3 Node2 Node5 Node7 Node9 End");

    auto graph_edges = extract_edges(g);
    std::set<std::pair<std::string, std::string>> expected_graph_edges = {
        {"Start", "Node3"},
        {"Node3", "Node2"},
        {"Node3", "Node5"},
        {"Node3", "Node7"},
        {"Node5", "Node9"},
        {"Node7", "Node9"},
        {"Node2", "End"},
        {"Node9", "End"},
    };
    assert(graph_edges == expected_graph_edges);

    auto idom = graph_hw::compute_dominators(g.num_nodes(), g.start_node, g.rev_adj, topo);
    Graph dom_tree = graph_hw::build_dominator_tree_graph(g, g.start_node, idom);
    std::set<std::pair<std::string, std::string>> expected_dom_edges = {
        {"Start", "Node3"},
        {"Node3", "Node2"},
        {"Node3", "Node5"},
        {"Node3", "Node7"},
        {"Node3", "Node9"},
        {"Node3", "End"},
    };
    assert(extract_edges(dom_tree) == expected_dom_edges);

    std::vector<uint32_t> rev_topo(topo.rbegin(), topo.rend());
    auto ipdom = graph_hw::compute_dominators(g.num_nodes(), g.end_node, g.adj, rev_topo);
    Graph postdom_tree = graph_hw::build_dominator_tree_graph(g, g.end_node, ipdom);
    std::set<std::pair<std::string, std::string>> expected_postdom_edges = {
        {"End", "Node2"},
        {"End", "Node9"},
        {"End", "Node3"},
        {"Node9", "Node5"},
        {"Node9", "Node7"},
        {"Node3", "Start"},
    };
    assert(extract_edges(postdom_tree) == expected_postdom_edges);
}

void test_random_dags_property() {
    std::mt19937_64 rng(424242);

    for (int trial = 0; trial < 300; ++trial) {
        const int num_orig = 1 + static_cast<int>(rng() % 25);
        // Pick arbitrary sparse external IDs and shuffle them so topological rank
        // does not trivially coincide with node ID order.
        std::vector<int64_t> ids;
        std::set<int64_t> used;
        while (static_cast<int>(ids.size()) < num_orig) {
            int64_t id = static_cast<int64_t>(rng() % 10000);
            if (used.insert(id).second) {
                ids.push_back(id);
            }
        }
        std::shuffle(ids.begin(), ids.end(), rng);

        // Edge probability varies across trials to generate isolated nodes,
        // multiple components, diamonds, and dense DAGs.
        const int edge_prob_pct = static_cast<int>(rng() % 65);
        std::ostringstream input;
        for (int i = 0; i < num_orig; ++i) {
            input << ids[i];
            for (int j = i + 1; j < num_orig; ++j) {
                if (static_cast<int>(rng() % 100) < edge_prob_pct) {
                    input << ' ' << ids[j];
                }
            }
            input << '\n';
        }

        std::istringstream in(input.str());
        std::ostringstream err;
        auto res = graph_hw::parse_graph(in, err);
        assert(res.graph.has_value());

        Graph g = std::move(*res.graph);
        graph_hw::add_start_and_end(g);
        assert(graph_hw::find_cycle(g).empty());

        std::vector<uint32_t> topo = graph_hw::topological_sort(g);
        const uint32_t total = g.num_nodes();
        assert(topo.size() == total);
        assert(topo.front() == g.start_node);
        assert(topo.back() == g.end_node);

        std::vector<uint32_t> pos(total, 0);
        for (uint32_t i = 0; i < total; ++i) {
            pos[topo[i]] = i;
        }
        for (uint32_t u = 0; u < total; ++u) {
            for (uint32_t v : g.adj[u]) {
                assert(pos[u] < pos[v]);
            }
        }

        // Compare forward dominators against brute-force definition.
        std::vector<uint32_t> idom =
            graph_hw::compute_dominators(total, g.start_node, g.rev_adj, topo);
        std::vector<uint32_t> bf_idom =
            brute_force_dominators(total, g.start_node, g.adj);
        assert(idom == bf_idom);

        // Compare postdominators against brute-force definition on reversed graph.
        std::vector<uint32_t> rev_topo(topo.rbegin(), topo.rend());
        std::vector<uint32_t> ipdom =
            graph_hw::compute_dominators(total, g.end_node, g.adj, rev_topo);
        std::vector<uint32_t> bf_ipdom =
            brute_force_dominators(total, g.end_node, g.rev_adj);
        assert(ipdom == bf_ipdom);
    }
}

void test_cycles() {
    auto check_has_cycle = [](const std::string& text) {
        std::istringstream in(text);
        std::ostringstream err;
        auto res = graph_hw::parse_graph(in, err);
        assert(res.graph.has_value());
        Graph g = std::move(*res.graph);
        graph_hw::add_start_and_end(g);
        std::vector<int64_t> cycle = graph_hw::find_cycle(g);
        assert(cycle.size() >= 2);
        assert(cycle.front() == cycle.back());

        // Verify every consecutive pair in the reported cycle is a real edge.
        std::set<std::pair<int64_t, int64_t>> orig_edges;
        for (uint32_t u = 1; u < g.end_node; ++u) {
            for (uint32_t v : g.adj[u]) {
                if (v != g.start_node && v != g.end_node) {
                    orig_edges.insert({g.external_ids[u], g.external_ids[v]});
                }
            }
        }
        for (size_t i = 0; i + 1 < cycle.size(); ++i) {
            assert(orig_edges.count({cycle[i], cycle[i + 1]}) == 1);
        }
    };

    // 1. Self-loop
    check_has_cycle("7 7\n");
    // 2. 2-cycle
    check_has_cycle("1 2\n2 1\n");
    // 3. Pure-cycle component (no source!) next to an acyclic component
    check_has_cycle("1 2\n10 20\n20 30\n30 10\n");
    // 4. Cycle behind an acyclic prefix
    check_has_cycle("1 2\n2 3\n3 4\n4 5\n5 3\n");
}

void test_bad_inputs_and_warnings() {
    auto expect_parse_error = [](const std::string& text) {
        std::istringstream in(text);
        std::ostringstream err;
        auto res = graph_hw::parse_graph(in, err);
        assert(!res.graph.has_value());
        assert(!res.error_message.empty());
    };

    // Empty and whitespace-only inputs
    expect_parse_error("");
    expect_parse_error("   \t  \r\n  \n");
    // Non-integer token
    expect_parse_error("3 5 foo\n");
    // Wrong delimiter (comma)
    expect_parse_error("3,5,7\n");
    // Negative ID
    expect_parse_error("3 -5\n");
    // Overflowing ID (> INT64_MAX)
    expect_parse_error("3 9223372036854775808\n");

    // Duplicate node lines and duplicate edges produce warnings on stderr and merge cleanly.
    {
        std::istringstream in("3 5 5\r\n\r\n3 7\r\n42\r\n");
        std::ostringstream err;
        auto res = graph_hw::parse_graph(in, err);
        assert(res.graph.has_value());
        std::string warnings = err.str();
        assert(warnings.find("multiple lines") != std::string::npos);
        assert(warnings.find("duplicate edge") != std::string::npos);

        Graph g = std::move(*res.graph);
        graph_hw::add_start_and_end(g);
        auto edges = extract_edges(g);
        // Node 42 is isolated, so it must get both Start -> Node42 and Node42 -> End.
        assert(edges.count({"Start", "Node42"}) == 1);
        assert(edges.count({"Node42", "End"}) == 1);
        assert(edges.count({"Node3", "Node5"}) == 1);
        assert(edges.count({"Node3", "Node7"}) == 1);
    }
}

void test_large_chain_iterative() {
    // 100,000-node chain to verify iterative traversal does not overflow the stack.
    constexpr int kChainLen = 100000;
    std::ostringstream input;
    for (int i = 0; i < kChainLen - 1; ++i) {
        input << i << ' ' << (i + 1) << '\n';
    }
    std::istringstream in(input.str());
    std::ostringstream err;
    auto res = graph_hw::parse_graph(in, err);
    assert(res.graph.has_value());

    Graph g = std::move(*res.graph);
    graph_hw::add_start_and_end(g);
    assert(graph_hw::find_cycle(g).empty());

    auto topo = graph_hw::topological_sort(g);
    assert(topo.size() == static_cast<size_t>(kChainLen + 2));
    auto idom = graph_hw::compute_dominators(g.num_nodes(), g.start_node, g.rev_adj, topo);
    assert(idom[g.end_node] == static_cast<uint32_t>(kChainLen));
}

void test_cli_and_graphviz_dot() {
    const std::filesystem::path tmp_dir = "build_test_tmp";
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);

    const int rc = std::system(
        "./graph tests/golden.txt --out-dir build_test_tmp > build_test_tmp/stdout.txt 2> build_test_tmp/stderr.txt");
    assert(WIFEXITED(rc) && WEXITSTATUS(rc) == 0);

    std::ifstream out_file(tmp_dir / "stdout.txt");
    std::string line;
    std::getline(out_file, line);
    assert(line == "Start Node3 Node2 Node5 Node7 Node9 End");

    for (const char* name : {"graph.dot", "dom.dot", "postdom.dot"}) {
        const std::filesystem::path dot_path = tmp_dir / name;
        assert(std::filesystem::exists(dot_path));
        const std::string cmd =
            "dot -Tsvg " + dot_path.string() + " -o " + (tmp_dir / (std::string(name) + ".svg")).string();
        const int dot_rc = std::system(cmd.c_str());
        assert(WIFEXITED(dot_rc) && WEXITSTATUS(dot_rc) == 0);
    }

    // Cycle input must exit with code 2 and produce no DOT files.
    const std::filesystem::path cycle_dir = tmp_dir / "cycle_out";
    std::ofstream cyc_in(tmp_dir / "cycle.txt");
    cyc_in << "10 20\n20 10\n";
    cyc_in.close();

    const int cyc_rc = std::system(
        "./graph build_test_tmp/cycle.txt --out-dir build_test_tmp/cycle_out > build_test_tmp/cyc_out.txt 2> build_test_tmp/cyc_err.txt");
    assert(WIFEXITED(cyc_rc) && WEXITSTATUS(cyc_rc) == 2);
    assert(!std::filesystem::exists(cycle_dir / "graph.dot"));

    std::filesystem::remove_all(tmp_dir);
}

} // namespace

int main() {
    test_golden_example();
    test_random_dags_property();
    test_cycles();
    test_bad_inputs_and_warnings();
    test_large_chain_iterative();
    test_cli_and_graphviz_dot();
    std::cout << "All tests passed successfully.\n";
    return 0;
}
