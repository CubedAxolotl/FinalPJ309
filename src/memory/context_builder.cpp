// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <utility>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    // TODO: total the tokens; if they fit, keep everything. Otherwise push
    // every unprotected item onto a MinHeap keyed on (drop_rank(role), index)
    // and pop/drop until the total fits or the heap is empty.
    //
    // Clues:
    //  * Heap entries:  MinHeap<std::pair<int, std::size_t>> heap;
    //    std::pair compares .first, then .second, which is exactly
    //    "lowest rank first, then oldest first".
    //  * "The last keep_recent items" start at index items.size() - keep_recent,
    //    but these are unsigned: if keep_recent > items.size() that
    //    subtraction wraps around to a huge number. Handle that case first.
    //  * A vector<bool> keep(items.size(), true) makes the final pass easy:
    //    collect the indices still marked true, in ascending order.
    //  * total_tokens is the sum of the KEPT items; over_budget is
    //    total_tokens > budget.
    ContextPlan plan;
    size_t n = items.size();

    std::size_t total = 0;//tokens being kept

    for(std::size_t i =0; i<n; i++){
        total += items[i].tokens;
    }

    std::vector<bool> keep(n,true);//keep every itme


    if (total>budget){
        std::size_t firstRecent =0;
        if (keep_recent <n){
            firstRecent = n-keep_recent;
        }
    

    MinHeap<std::pair<int, std::size_t>> heap;

    for (std::size_t i=0; i<n; i++){
         bool isSystem = false;
        if (items[i].role == Role::System) {//sys msg shouldn't be dropped
            isSystem = true;
        }
        bool isPinned = items[i].pinned;//pinned msgs shoudlnt be dropped either

        bool isRecent = false;

        if (i >= firstRecent) {//one of the last keep_recent msgs
            isRecent = true;
        }

        if(!isSystem && !isPinned && !isRecent){//not protected,
            heap.push(std::make_pair(drop_rank(items[i].role), i));
        }
    }   
    //keep droping the cheapest item until you meed the budget
    while (total>budget && !heap.empty()){
         std::pair<int, std::size_t> next = heap.pop();//next item to drop
         std::size_t index = next.second;

         keep[index] = false;
         total -= items[index].tokens;
    }
}
    


    for (std::size_t i = 0; i < n; i++) {//collects kept indices
        if (keep[i]) {
            plan.keep.push_back(i);
        }
    }

    plan.total_tokens = total;

    if (total > budget) {//only possible if the protected items alone don't fit
        plan.over_budget = true;
    }
    else {
        plan.over_budget = false;
    }

    return plan;
}
