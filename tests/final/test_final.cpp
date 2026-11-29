// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <random>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================
// allow/deny for the allowlist, allow/deny for patterns, ask/allow for confirm
TEST(pol_each_policy_allow_deny_ask) {
    CommandRequest ls;
    ls.program = "ls";
    CommandRequest rm;
    rm.program = "rm";
    rm.args = {"-rf", "/"};
    CommandRequest git;
    git.program = "git";
    git.args = {"status"};

    AllowlistPolicy allow({"ls", "git"});
    CHECK(allow.evaluate(ls).kind == Decision::Kind::Allow);
    CHECK(allow.evaluate(rm).kind == Decision::Kind::Deny);
    CHECK_EQ(allow.evaluate(rm).policy, std::string("allowlist"));

    ArgumentPatternPolicy pat({"", ";", "rm -rf"});//empty patter
    CHECK(pat.evaluate(ls).kind == Decision::Kind::Allow);
    CHECK(pat.evaluate(rm).kind == Decision::Kind::Deny);//"rm -rf /" contains "rm -rf"
    CommandRequest semi;
    semi.program = "cat";
    semi.args = {"a;", "rm", "b"};
    CHECK(pat.evaluate(semi).kind == Decision::Kind::Deny);//contains ";"

    ConfirmPolicy conf({"git"});
    CHECK(conf.evaluate(git).kind == Decision::Kind::Ask);
    CHECK(conf.evaluate(ls).kind == Decision::Kind::Allow);
    CHECK(!conf.evaluate(git).reason.empty());// never empty
}

// a denied request is not recorded
TEST(pol_rate_limit_zero_and_bounded_memory) {
    ManualClock clock(0);
    CommandRequest req;
    req.program = "ls";

    RateLimitPolicy none(0, 10.0, clock);
    CHECK(none.evaluate(req).kind == Decision::Kind::Deny);
    CHECK_EQ(none.tracked(), 0u);

    RateLimitPolicy p(3, 5.0, clock);
    for (int i = 0; i < 100; i++) {//one request every second for 100 seconds, bam bam
        p.evaluate(req);
        CHECK(p.tracked() <= 3u);//never stores more than max
        clock.advance(1);
    }
    //after a gap longer than the window, every old timestamp is gone
    clock.advance(10);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);
    CHECK_EQ(p.tracked(), 1u);//everything older left the window
}

// empty chain denies; all-allow returns "chain"; nested Deny keeps the leaf's name
TEST(pol_chain_empty_nested_and_all_allow) {
    CommandRequest req;
    req.program = "rm";

    PolicyChain empty;
    Decision d = empty.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("chain"));

    PolicyChain allOk;
    REQUIRE(!allOk.add(nullptr));//null 
    REQUIRE(allOk.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "a")));
    REQUIRE(allOk.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "b")));
    CHECK_EQ(allOk.size(), 2u);
    d = allOk.evaluate(req);
    CHECK(d.kind == Decision::Kind::Allow);
    CHECK_EQ(d.policy, std::string("chain"));
    CHECK(!d.reason.empty());

    auto inner = std::make_unique<PolicyChain>();//nested chains
    REQUIRE(inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"})));
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();

    PolicyChain outer;
    REQUIRE(outer.add(std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask")));
    REQUIRE(outer.add(std::move(inner)));
    REQUIRE(outer.add(std::move(after)));
    d = outer.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);//Deny beats the earlier Ask
    CHECK_EQ(d.policy, std::string("allowlist"));//the LEAF name, not "chain"
    CHECK_EQ(after_ptr->calls, 0);
}


// empty heap throws,greater turns the same code into a max-heap clear works
TEST(heap_empty_throws_and_max_heap) {
    MinHeap<int> h;
    CHECK_THROWS(h.top(), std::out_of_range);
    CHECK_THROWS(h.pop(), std::out_of_range);

    h.push(7);
    CHECK_EQ(h.pop(), 7);
    CHECK(h.empty());
    CHECK_THROWS(h.pop(), std::out_of_range);//empty again

    MinHeap<int, std::greater<int>> maxh;//same class, reversed comparator

    for (int x : {2, 9, 2, 5, 9, 1}) {
        maxh.push(x);
    }

    std::vector<int> got;
    while (!maxh.empty()) {
        got.push_back(maxh.pop());
    }

    
    CHECK_EQ(got, (std::vector<int>{9, 9, 5, 2, 2, 1}));//largest first, duplicates kept

    h.push(3);
    h.push(1);
    h.clear();

    CHECK(h.empty());
}

// k = 0, empty input, k > n, the spec's example, and a lambda on a type with no operator<
TEST(heap_top_k_edge_cases) {
    std::vector<int> v = {5, 1, 9, 3, 7};
    CHECK_EQ(top_k(v, 0), (std::vector<int>{}));
    CHECK_EQ(top_k(std::vector<int>{}, 3), (std::vector<int>{}));
    CHECK_EQ(top_k(v, 2), (std::vector<int>{9, 7}));//spec 4.1 example
    CHECK_EQ(top_k(v, 5), (std::vector<int>{9, 7, 5, 3, 1}));//k = n
    CHECK_EQ(top_k(v, 50), (std::vector<int>{9, 7, 5, 3, 1}));//k > n: everything, largest first

    struct Item {//no operator
        int score;
        int id;
    };

    std::vector<Item> items = {{3, 0}, {8, 1}, {1, 2}, {6, 3}};

    auto byScore = [](const Item& a, const Item& b) { 
        return a.score < b.score; 
    };

    std::vector<Item> best = top_k(items, 2, byScore);
    REQUIRE(best.size() == 2u);
    CHECK_EQ(best[0].id, 1);//score 8
    CHECK_EQ(best[1].id, 3);//score 6
}

// agrees with a full sort on random data; prints top_k vs std::sort on 100,000 numbers
TEST(heap_top_k_matches_sort_and_timing) {
    std::mt19937 rng(309);//fixed seed 
    std::uniform_int_distribution<int> dist(0, 1000000);
    std::vector<int> v;


    for (int i= 0; i <100000; i++) {
        v.push_back(dist(rng));
    }

    for (std::size_t k : {1u, 10u, 137u, 1000u}) {//several k, checked against a full sort
        std::vector<int> sorted = v;
        std::sort(sorted.begin(), sorted.end(), std::greater<int>());
        sorted.resize(k);
        CHECK_EQ(top_k(v, k), sorted);
    }

    //timing: top_k with k = 10 vs std::sort of all 100,000
    auto t0 = std::chrono::steady_clock::now();
    std::vector<int> best = top_k(v, 10);
    auto t1 = std::chrono::steady_clock::now();
    std::vector<int> copy = v;
    std::sort(copy.begin(), copy.end(), std::greater<int>());
    auto t2 = std::chrono::steady_clock::now();

    double heapMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double sortMs = std::chrono::duration<double, std::milli>(t2 - t1).count();

    std::printf("    [timing] n=100000: top_k(k=10) %.3f ms, std::sort %.3f ms\n", heapMs, sortMs);
    CHECK_EQ(best[0], copy[0]);
}

// everything fits then keep all; system, pinned and recent items survive even when over budget
TEST(ctx_protected_items_survive) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     //0  protected (system)
        {Role::Tool, 10, false},       //1
        {Role::Assistant, 10, true},   //2  protected (pinned)
        {Role::Tool, 10, false},       //3
        {Role::User, 10, false},       //4  protected (recent)
        {Role::Tool, 10, false}};      // 5  protected (recent)

    ContextPlan all = select_context(items, 60, 2);//exactly fits, total 60
    CHECK_EQ(all.keep,(std::vector<std::size_t>{0, 1, 2, 3, 4, 5}));
    CHECK_EQ(all.total_tokens, std::size_t{60});
    CHECK(!all.over_budget);

    ContextPlan tight = select_context(items, 5, 2);//way too small, drop every unprotected item
    CHECK_EQ(tight.keep, (std::vector<std::size_t>{0, 2, 4, 5}));//tools 1 and 3 gone, the rest is protected
    CHECK_EQ(tight.total_tokens, std::size_t{40});
    CHECK(tight.over_budget);//protected items alone are over 5

    ContextPlan allRecent = select_context(items, 5, 100);//keep_recent > size, everything protected
    CHECK_EQ(allRecent.keep.size(),std::size_t{6});
    CHECK(allRecent.over_budget);

    ContextPlan none = select_context(std::vector<ContextItem>{}, 10, 4);//empty conversation
    CHECK(none.keep.empty());
    CHECK_EQ(none.total_tokens, std::size_t{0});
    CHECK(!none.over_budget);
}

// tools go first even when they are newer, then oldest of the next rank; stop as soon as it fits
TEST(ctx_drop_order_tools_then_oldest) {
    std::vector<ContextItem> items{
        {Role::User, 10, false},       //0 rank 2, dropped last
        {Role::Assistant,30, false},  //1 rank 1, oldest assistant, dropped 3rd
        {Role::Assistant, 10, false},  //2 rank 1, dropped 4th if needed
        {Role::Tool, 5, false},        //3 rank 0, oldest tool, dropped 1st
        {Role::Tool,5, false},        //4 rank 0, dropped 2nd
        {Role::User, 10, false}};      //5 recent (keep_recent= 1)
    // total = 70

    ContextPlan p1 = select_context(items, 65, 1);//one tool is enough
    CHECK_EQ(p1.keep, (std::vector<std::size_t>{0, 1, 2, 4, 5}));
    CHECK_EQ(p1.total_tokens, std::size_t{65});

    ContextPlan p2= select_context(items, 40, 1);//both tools 60, then the OLDEST assistant 30
    CHECK_EQ(p2.keep, (std::vector<std::size_t>{0, 2, 5}));//stopped as soon as it fit
    CHECK_EQ(p2.total_tokens, std::size_t{30});
    CHECK(!p2.over_budget);

    ContextPlan p3 = select_context(items, 15, 1);//tools both assistants
    CHECK_EQ(p3.keep, (std::vector<std::size_t>{5}));
    CHECK_EQ(p3.total_tokens, std::size_t{10});
    CHECK(!p3.over_budget);
}


int main(int argc, char** argv) { return mt::run_all(argc, argv); }
