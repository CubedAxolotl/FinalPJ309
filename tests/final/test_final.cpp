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



// Skill index

// a repeated word posts its doc once, word_count, empty query, k = 0, unknown words
TEST(index_postings_once_and_empty_cases) {
    SkillIndex ix;
    ix.add(0, "table table TABLE format");//"table" three times, doc 0 posted once
    ix.add(1, "format numbers");

    REQUIRE(ix.postings("table") != nullptr);
    CHECK_EQ(*ix.postings("table"), (std::vector<std::size_t>{0}));
    CHECK_EQ(*ix.postings("format"), (std::vector<std::size_t>{0, 1}));
    CHECK(ix.postings("missing")== nullptr);
    CHECK_EQ(ix.word_count(), std::size_t{3});//table, format,numbers

    CHECK_EQ(ix.search("", 5),(std::vector<std::size_t>{}));//empty query
    CHECK_EQ(ix.search("format", 0), (std::vector<std::size_t>{}));//k = 0
    CHECK_EQ(ix.search("nothing here", 5), (std::vector<std::size_t>{}));//no words
    CHECK_EQ(ix.search("format format", 5), (std::vector<std::size_t>{0, 1}));//repeated query word counts once, tie goes to smaller id
}
//helper func
// makes a word out of letters only.
static std::string test_word(int n) {
    std::string w;
    w += static_cast<char>('a' + (n /26) %26);
    w += static_cast<char>('a'+ n %26);
    return w;
}

// agrees with linear_search, prints average time per query for 100, 1,000, 5,000 documents
TEST(index_matches_linear_and_timing) {
    std::mt19937 rng(309);//fixed seed
    std::uniform_int_distribution<int> pickWord(0, 599);//600 word vocabulary

    for (int n : {100, 1000, 5000}) {
        //n documents of 8 random words.
        SkillIndex ix;
        std::vector<std::string> docs;
        for (int d= 0; d < n; d++) {
            std::string text;
            for (int w =0; w < 8; w++) {
                text += test_word(pickWord(rng)) + " ";
            }
            docs.push_back(text);
            ix.add(static_cast<std::size_t>(d), text);
        }

        std::vector<std::string> queries;//50 two word queries
        for (int q = 0; q < 50; q++) {
            queries.push_back(test_word(pickWord(rng)) + " " + test_word(pickWord(rng)));
        }

        for (std::size_t q = 0; q < queries.size(); q++) {//same answers as the provided baseline
            CHECK_EQ(ix.search(queries[q], 5), linear_search(docs, queries[q], 5));
        }

        //timing (average milliseconds per query)
        auto t0= std::chrono::steady_clock::now();
        for (std::size_t q = 0; q < queries.size(); q++) {
            ix.search(queries[q], 5);
        }
        auto t1 = std::chrono::steady_clock::now();
        for (std::size_t q = 0; q < queries.size(); q++) {
            linear_search(docs, queries[q], 5);
        }
        auto t2 = std::chrono::steady_clock::now();

        double indexMs = std::chrono::duration<double, std::milli>(t1 -t0).count() / queries.size();
        double linearMs = std::chrono::duration<double, std::milli>(t2 -t1).count() / queries.size();
        std::printf("    [timing] %5d docs: index %.4f ms/query, linear %.4f ms/query\n", n, indexMs, linearMs);
    }
}


// lru cache


// get refreshes recency, put on an existing key updates without evicting, hit/miss/eviction counts
TEST(lru_get_refreshes_put_updates_and_stats) {
    LruCache<std::string, int> c(3);
    c.put("a", 1);
    c.put("b", 2);
    c.put("c", 3);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "b", "a"}));

    REQUIRE(c.get("a") != nullptr);//hit: a moves from the tail to the front
    CHECK_EQ(*c.get("a"), 1);//second hit
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"a", "c", "b"}));

    c.put("c", 30);//existing key, new value, nothing evicted
    CHECK_EQ(c.size(), std::size_t{3});
    CHECK_EQ(*c.get("c"), 30);//third hit
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a", "b"}));
    CHECK_EQ(c.stats().evictions, std::size_t{0});

    CHECK(c.get("zzz")==nullptr);//miss, and it isn't inserted
    CHECK_EQ(c.size(), std::size_t{3});

    c.put("d", 4);//evicts the tail, b
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "c", "a"}));

    CHECK(c.contains("a"));//contains does not change order or stats
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "c", "a"}));

    CHECK_EQ(c.stats().hits, std::size_t{3});
    CHECK_EQ(c.stats().misses, std::size_t{1});
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// capacity 0 stores nothing, capacity 1 always holds the newest key
TEST(lru_capacity_zero_and_one) {
    LruCache<int, std::string> zero(0);//capacity zero
    zero.put(1, "one");
    CHECK_EQ(zero.size(), std::size_t{0});
    CHECK(zero.get(1) == nullptr);
    CHECK_EQ(zero.stats().misses, std::size_t{1});
    CHECK_EQ(zero.stats().evictions, std::size_t{0});

    LruCache<int, std::string> one(1);//cacapcity one

    one.put(1, "one");
    one.put(2, "two");//evicts 1

    CHECK(!one.contains(1));
    REQUIRE(one.get(2) != nullptr);
    CHECK_EQ(*one.get(2), std::string("two"));

    one.put(2, "TWO");//update, no eviction

    CHECK_EQ(*one.get(2), std::string("TWO"));

    one.put(3, "three");//evicts 2

    CHECK_EQ(one.keys_mru_to_lru(), (std::vector<int>{3}));
    CHECK_EQ(one.stats().evictions, std::size_t{2});
}

// erase the head, a middle node, the tail, then the only node, clear keeps the stats
TEST(lru_erase_head_middle_tail_and_clear) {
    LruCache<int, int> c(5);
    for (int i=1; i<= 5; i++) {//fill
        c.put(i, i * 10);
    }
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{5, 4, 3, 2, 1}));

    CHECK(c.erase(5));//head
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 3, 2, 1}));
    CHECK(c.erase(3));//middle
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 2, 1}));
    CHECK(c.erase(1));//tail
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{4, 2}));
    CHECK(!c.erase(99));//Doesn't exist
    CHECK_EQ(c.size(), std::size_t{2});

    c.put(6, 60);//the list must still work at both ends after the erases

    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{6, 4, 2}));
    REQUIRE(c.get(2) != nullptr);//the tail moves to the front
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{2, 6, 4}));

    CHECK(c.erase(2));
    CHECK(c.erase(6));
    CHECK(c.erase(4));//the only node left then head and tail both become null

    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{}));

    c.put(7, 70);//still usable after being emptied

    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{7}));

    std::size_t hitsBefore = c.stats().hits;

    c.clear();

    CHECK_EQ(c.size(), std::size_t{0});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{}));
    CHECK_EQ(c.stats().hits, hitsBefore);//clear keeps the stats
    c.put(8, 80);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<int>{8}));
}

// memory index

//  helper func: collects the ids in in-order order
static std::vector<std::uint64_t> bst_ids(const MemoryIndex& t) {
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id);});
    return ids;
}

// duplicate insert rejected, find, in-order sorted, height of a tree drawn by hand
TEST(bst_insert_find_duplicate_and_height) {
    MemoryIndex t;

    CHECK_EQ(t.height(), std::size_t{0});//empty

    REQUIRE(t.insert(MemoryRecord{50, "fifty"}));

    CHECK_EQ(t.height(), std::size_t{1});//single node

    for (std::uint64_t id : {30, 70, 20, 40, 60, 80, 45}) {//build bst
        REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    }

    CHECK_EQ(t.height(), std::size_t{4});//50->30->40->45
    CHECK_EQ(t.size(), std::size_t{8});

    CHECK(!t.insert(MemoryRecord{40, "again"}));//if its a duplicated then its rejected
    CHECK_EQ(t.size(), std::size_t{8});//nothing changed
    REQUIRE(t.find(40) != nullptr);
    CHECK_EQ(t.find(40)->text, std::string("m40"));//old text kept

    CHECK(t.find(55) == nullptr);
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{20, 30, 40, 45, 50, 60, 70, 80}));
}

// leaf, one child, two children, the root, then empty the tree
TEST(bst_remove_all_three_cases_and_root) {
    MemoryIndex t;

    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80, 75, 90, 77}) {//fills the bst
        REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    }

    CHECK(t.remove(20));//leaf
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{30, 40, 50, 60, 70, 75, 77, 80, 90}));
    CHECK(t.remove(30));//now has one child 40 then 50's left becomes 40
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{40, 50, 60, 70, 75, 77, 80, 90}));

    CHECK(t.remove(70));//two children, the successor should be 75, which has a right child of 77
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{40, 50, 60, 75, 77, 80, 90}));
    REQUIRE(t.find(77)!= nullptr);//77 was not lost
    CHECK_EQ(t.find(75)->text, std::string("m75"));//the record moved with its id
    CHECK(t.find(70) == nullptr);

    CHECK(t.remove(50));//the root, with two children
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{40, 60, 75, 77, 80, 90}));
    CHECK(!t.remove(50));//already removed
    CHECK(!t.remove(999));//never inserted
    CHECK_EQ(t.size(), std::size_t{6});

    for (std::uint64_t id : {60, 40, 90, 77, 75, 80}) {//empty it
        CHECK(t.remove(id));
    }

    CHECK_EQ(t.size(), std::size_t{0});
    CHECK_EQ(t.height(), std::size_t{0});
    CHECK(t.insert(MemoryRecord{1, "back"}));//still usable
    CHECK_EQ(bst_ids(t), (std::vector<std::uint64_t>{1}));
}

// prints the height after inserting 1 through 1000 in order vs shuffled, 5000 sequential ids still work
TEST(bst_sequential_vs_shuffled_height) {
    MemoryIndex inOrder;

    for(std::uint64_t id =1; id <= 1000; id++) {
        inOrder.insert(MemoryRecord{id, "x"});
    }

    std::vector<std::uint64_t> ids;
    for(std::uint64_t id = 1; id <= 1000; id++) {
        ids.push_back(id);
    }
    std::mt19937 rng(309);
    std::shuffle(ids.begin(), ids.end(), rng);
    MemoryIndex shuffled;

    for(std::size_t i =0; i < ids.size(); i++) {
        shuffled.insert(MemoryRecord{ids[i], "x"});
    }

    std::printf("    [height] ids 1..1000 in order: %zu, shuffled: %zu\n", inOrder.height(), shuffled.height());
    CHECK_EQ(inOrder.height(), std::size_t{1000});
    CHECK(shuffled.height() < 50);//about 2-3 x log2(1000)
    CHECK_EQ(bst_ids(shuffled), bst_ids(inOrder));//same records in the same in-order

    for (std::size_t i = 0; i < ids.size(); i++) {//remove everything in random order
        CHECK(shuffled.remove(ids[i]));
    }
    CHECK_EQ(shuffled.size(), std::size_t{0});

    MemoryIndex big;//5,000 sequential ids
    for(std::uint64_t id = 1; id <= 5000; id++) {
        big.insert(MemoryRecord{id, "x"});
    }
    REQUIRE(big.find(5000) != nullptr);
    CHECK_EQ(big.height(), std::size_t{5000});
}

// Dep Graph

// a chain, a self-loop, a 3 node cycle, a cycle not through the root, a missing requirement, an unknown root
TEST(graph_chain_cycles_and_missing_messages) {
    std::vector<std::string> order;
    std::string error;

    DepGraph chain;//a > b > c

    for (const char* n : {"a", "b", "c"}) {
        chain.add_node(n);
    }
    chain.add_edge("a", "b");
    chain.add_edge("b", "c");

    REQUIRE(chain.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"}));//requirements first, root should be last

    CHECK(!chain.add_node("a"));//already a node
    CHECK(!chain.add_edge("a", "b"));//edge already exists
    CHECK(!chain.add_edge("nope", "a"));//from must be a node
    CHECK(!chain.order_from("zzz", &order, &error));
    CHECK_EQ(error, std::string("unknown: zzz"));

    DepGraph self;//a > a

    self.add_node("a");
    self.add_edge("a", "a");
    CHECK(!self.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> a"));

    DepGraph three;//a > b > c > a

    for (const char* n : {"a", "b", "c"}) {
        three.add_node(n);
    }
    three.add_edge("a", "b");
    three.add_edge("b", "c");
    three.add_edge("c", "a");
    CHECK(!three.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> b -> c -> a"));

    DepGraph inner;//a > b > c > b: the cycle does not go through the root

    for (const char* n : {"a", "b", "c"}) {
        inner.add_node(n);
    }

    inner.add_edge("a", "b");
    inner.add_edge("b", "c");
    inner.add_edge("c", "b");
    CHECK(!inner.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: b -> c -> b"));//a is not part

    DepGraph missing;//a > b > gone

    missing.add_node("a");
    missing.add_node("b");
    missing.add_edge("a", "b");

    REQUIRE(missing.add_edge("b", "gone"));//to does not have to exist yet
    CHECK(!missing.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("missing: gone (required by b)"));
    CHECK_EQ(missing.requirements("b"), (std::vector<std::string>{"gone"}));
    CHECK(missing.requirements("nobody").empty());
}

// a bigger diamond loads each skill exactly once; dependents is nearest first, then by name
TEST(graph_diamond_once_and_dependents_order) {
    DepGraph g;

    for(const char* n : {"app", "ui", "db", "log", "base"}) {
        g.add_node(n);
    }

    g.add_edge("app", "ui");
    g.add_edge("app", "db");
    g.add_edge("ui", "log");
    g.add_edge("db", "log");
    g.add_edge("log", "base");

    std::vector<std::string> order;
    std::string error;

    REQUIRE(g.order_from("app", &order, &error));//reaching log twice is not a cycle
    CHECK_EQ(order, (std::vector<std::string>{"base", "log", "ui", "db", "app"}));//each exactly once

    //dependents of base, log (distance 1), ui + db (distance 2, sorted by name), app (distance 3)
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"log", "db", "ui", "app"}));
    CHECK(g.dependents("app").empty());//nothing requires app

    //with a cycle (base > app) BFS must still stop, and never list base itself
    g.add_edge("base", "app");
    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"log", "db", "ui", "app"}));

    //dependents of a skill that doesn't exist (a missing requirement) still works
    DepGraph m;

    m.add_node("release");
    m.add_node("notes");
    m.add_edge("release", "changelog");//changelog is not a node
    m.add_edge("notes", "release");
    
    CHECK_EQ(m.dependents("changelog"), (std::vector<std::string>{"release", "notes"}));
}


int main(int argc, char** argv) { return mt::run_all(argc, argv); }
