// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <queue>
#include <utility>

const int WHITE =0;
const int RED=1;
const int BLUE = 2;

bool DepGraph::dfs(const std::string& node, std::unordered_map<std::string, int>& color, std::vector<std::string>& path, std::vector<std::string>* out, std::string* error) const {

    color[node]= RED;//node on search path.
    path.push_back(node);

    const std::vector<std::string>& reqs = requirements(node);

    for (std::size_t i=0;i< reqs.size();i++){
        const std::string& next = reqs[i];

        //next is is not a node
        if (!has_node(next)){
            *error = "missing: " + next + " (required by "+ node +")";
            return false;
        }

        //not in map then its white
        int nextColor = WHITE;
        auto it = color.find(next);
        if(it != color.end()){
            nextColor = it->second;
        }

        if (nextColor == RED){
            std::size_t start = 0;//where next is

            for (std::size_t j= 0; j < path.size(); j++) {
                if (path[j] == next) {
                    start = j;
                    break;
                }

            }
            std::string msg = "cycle: ";

            for (std::size_t j= start; j < path.size(); j++) {//path from next to the current node
                msg += path[j] + " -> ";
            }

            msg += next;
            *error = msg;
            return false;
        }

        //next is white, visit it
        if (nextColor== WHITE){
            if (!dfs(next, color, path, out, error)) {
                return false;
            }
        }
    }
    color[node]= BLUE;
    path.pop_back();
    out->push_back(node);
    return true;
}

bool DepGraph::add_node(const std::string& name) {
    // TODO
    if (requires_.find(name)!= requires_.end()){// already a node
        return false;
    }

    requires_[name] = std::vector<std::string>();//new node
    return true;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    // TODO
    auto it = requires_.find(from);
    if (it == requires_.end()) {//from must be a node
        return false;
    }

    std::vector<std::string>& reqs = it->second;

    for (std::size_t i = 0; i <reqs.size(); i++) {
        if (reqs[i] == to) {//this edge already exists
            return false;
        }
    }

    reqs.push_back(to);
    required_by_[to].push_back(from);
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    // TODO
    if (requires_.find(name)== requires_.end()) {
        return false;
    }
    return true;
}

std::size_t DepGraph::node_count() const noexcept {
    // TODO
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    // TODO: return the stored list; for an unknown name return a reference
    // to an empty vector that outlives the call (e.g. a function-local
    // static const).
    static const std::vector<std::string> kNone;//empty list

    auto it = requires_.find(name);//find
    if (it == requires_.end()){//unknown name
        return kNone;
    }
    return it->second;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    // TODO: DFS with three colors (white / gray = on the current path /
    // black = finished). Spec §6.2 gives the exact error strings, and
    // Appendix D traces the diamond.
    // Clues:
    //  * Keep a vector<string> path of the gray nodes: push_back when a node
    //    turns gray, pop_back when it turns black. When an edge reaches a
    //    gray node x, the cycle is the part of path from x to the end, then
    //    x again. Check yourself with a>b, a>c, c>a: the answer is
    //    "cycle: a -> c -> a" (b is already finished and must not appear).
    //  * Append a node to *out when it turns BLACK (after its requirements),
    //    never when it turns gray.
    //  * Order of checks for each edge: missing node, then gray (cycle),
    //    then white (visit). Black: skip, that is not a cycle.
    //  * Separators are exactly " -> " (space, dash, greater-than, space).
    if(!has_node(root)){
        *error = "unknown: "+root;
        return false;
    }
    out->clear();

    std::unordered_map<std::string, int> color;//every node starts white
    std::vector<std::string> path;

    return dfs(root, color, path, out, error);
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    // TODO: BFS over the reversed edges.
    // Clues:
    //  * Mark `name` itself as seen before you start, so a cycle can't add
    //    it to the result.
    //  * The order is by (distance, name). Easiest: sort each BFS level
    //    alphabetically before appending it. Sorting the whole result by
    //    name alone loses the nearest-first order.
    //  * std::queue<std::pair<std::string, int>> (node, distance) works, or
    //    process one level (a vector) at a time.
    std::unordered_map<std::string, int> dist;
    std::queue<std::string> frontierQueue;
    std::vector<std::pair<int, std::string>> found;

    dist[name] = 0;//insert to start of set
    frontierQueue.push(name);

    while (!frontierQueue.empty()){
        std::string cur = frontierQueue.front();
        frontierQueue.pop();
        int curDist = dist[cur];

        auto it = required_by_.find(cur);
        if(it == required_by_.end()){//nothing requires cur
            continue;
        }
        const std::vector<std::string>& needers = it->second;//skills that req cur

        for(std::size_t i=0; i< needers.size();i++){
            const std::string& next = needers[i];


            if (dist.find(next) != dist.end()) {//already discovered
                continue;
            }

            dist[next] = curDist+1;//one step further than cur
            frontierQueue.push(next);
            found.push_back(std::make_pair(curDist+1, next));
        }

    }

    std::sort(found.begin(), found.end());

    std::vector<std::string> result;
    for (std::size_t i = 0; i< found.size(); i++) {

        result.push_back(found[i].second);
        //
    }
    return result;

}
