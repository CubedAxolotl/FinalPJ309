// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <utility>

struct WorseMatch {
    bool operator()(const std::pair<std::size_t, std::size_t>& a, const std::pair<std::size_t, std::size_t>& b) const {
        
        if (a.first<b.first) {//a has the lower score then a is worse
            return true;
        }
        if (a.first > b.first) {//a has the higher score then  a is better
            return false;
        }



        //same score thrn the larger doc_id is worse
        if (a.second > b.second) {
            return true;
        }
        return false;
    }
};
void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    // TODO
    // Clue: use unique_tokens(text), not tokenize(text): a word that appears
    // twice in one document must post its doc_id only once.
    std::vector<std::string> words = unique_tokens(text);

    for (std::size_t i = 0; i < words.size(); i++) {
        //creates an empty posting list the first time we see a wor
        postings_[words[i]].push_back(doc_id);
    }


}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    // TODO
    // Clue: the map's keys are std::string, so find(word) with a
    // string_view does not compile in C++17: use find(std::string(word)).
    // Return the address of the vector inside the map (&it->second).
    auto it = postings_.find(std::string(word));

    if (it == postings_.end()) {//no document has this word
        return nullptr;
    }
    return &it->second;//address of the vector that inside the map
}

std::size_t SkillIndex::word_count() const noexcept {
    // TODO
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    // TODO: score documents using only the posting lists of the query's
    // words, then rank with top_k().
    // Clues:
    //  * Count with  std::unordered_map<std::size_t, std::size_t> score;
    //    walking the posting list of each word of unique_tokens(query)
    //    (a repeated query word counts once).
    //  * Put (score, doc_id) pairs in a vector and call top_k with a
    //    comparator meaning "a is WORSE than b": lower score is worse; with
    //    equal scores the LARGER doc_id is worse.
    //  * Don't copy the lambda in skill_index_linear.cpp: that one is a
    //    std::sort order ("a comes first"), the opposite direction.
    if (k == 0) {//nothing was asked
        return {};
    }

    std::vector<std::string> words= unique_tokens(query);//a repeated query word only counts once
    if (words.empty()) {//empty query

        return {};
    }

    //score[doc_id] = how many distinct query words that document contains
    std::unordered_map<std::size_t,std::size_t> score;

    for (std::size_t i= 0; i< words.size(); i++) {

        const std::vector<std::size_t>* list= postings(words[i]);

        if (list == nullptr) {//no document has this word
            continue;
        }

        for  (std::size_t j= 0; j < list->size();j++) {//only the documents that HAVE this word
            std::size_t doc = (*list)[j];
            score[doc] += 1;

        }
    }

    if (score.empty()) {//No query 
        return {};
    }

    //turn the scores into pairs for top_k
    std::vector<std::pair<std::size_t, std::size_t>> matches;
    for (const auto& entry : score) {//entry.first = doc_id, entry.second= its score'

        matches.push_back(std::make_pair(entry.second,entry.first));
    }

    //k best matches, best first, using the "a is worse than b" comparator
    std::vector<std::pair<std::size_t, std::size_t>> best = top_k(matches, k, WorseMatch());

    std::vector<std::size_t> result;
    for (std::size_t i = 0; i < best.size(); i++) {//keep only the doc ids
        result.push_back(best[i].second);
    }

    
    return result;
}
