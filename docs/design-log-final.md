# Final Project Design Log
**Author:** Emmanuel Ramirez Montoya · **P2 code used:** intructor reference · **P3 code used:** instructor reference
**Tools used:** Claude for debugging, formatting messy code, testing isolated pieces of code, testing.

<!-- 700–1,000 words. An argument, not a diary: say what you decided, what
     you rejected, and what evidence backs it up. Paste the numbers your
     tests print. Delete these comments before submitting. -->

## 1. LRU cache: why get and put are O(1)
<!-- List every pointer change in (a) a get() hit on a middle node and
     (b) a put() that evicts. Then argue O(1). -->
The cache takes the form of two strutures pointing at the same nodes: an unordered map from key to node and a doubly linked list in recency order. Making the head the most recent and tail the least recent. The map points at the keu and list descides who gets evicted. Every operation is built from unlink(n) and push_front(n).

- When a get() hits a middle node X between P and N and between H (head) and T(tail). X moves to the front. 
1. map_.find(key) finds X.
2. unlink(x) makes P->next = N and N->prev = P. X pointers become nullptr.
3. push_front(x): makes X->next = head_ and head_->prev = X. Makes head_=X.

- When put() of new key K when the chache is full, with tail T and Q before it. T is dropped and gets put in the front. 
1. unlink(T) makes Q->next = nullptr and tail_ = Q. T's pointers become nullptrs
2. map_.erase(T->key) is ran before T is deleted. 
3. new Node{K,V}, then push_front n->next = head->prev = n, head = n.
4. map_[K]=n

Since neither contain a loop, each pointer is made up of similar pointer operations and O(1) has operations.

## 2. Heap and top_k
<!-- Why is top_k O(n log k)? One measurement against a full sort. -->
top_k uses a min heap of at most k items. A new itme has to be larger than the current top_k, if it is then it pop an push otherwise it is skipped. A heap of k items is log k levels, so each items costs at most O(log k). If multiplied by the item cost of n, it gives O(n log k)


## 3. BST height
<!-- Your printed heights for ids 1..1000 inserted in order vs. shuffled.
     Why do sequential ids degenerate the tree, what does it do to find(),
     and what would fix it? -->
Inserting Ids in order from 1 to 1000 gave a heigh of 1000, shuffled with a predetermined seed gav 25. Sequentially, each id is larger than the last so the insert always goes to the right making it a linked list. This makes find() O(n) instead of O(log n). Shuffled insertions fill both sides so find stays O(n).  This could be fixed if instead of a binary seach tree, a self balancing tree was used.


## 4. Three colors in DFS
<!-- Why gray and black must be different. Give a small graph where a
     visited/not-visited DFS would report a cycle that is not there. -->

I ended up using the colors from the lectures slideds: white (not visited), red( on the current search path), blue( already visited). 

A cycle would have an edge leading back to a node still on the current path. A two color DFS every visited node looks like a cycle. 

Ex. 
A > B, A > C, B > D, C > D.

The DFS at A would visit A,B,B which finishes and turns blue. But then C connects to D again. With only two colors, D is already visited so the DFS is a false cycle. With three, D is blue, D is blue so it is skipped and the order is D, B, C, A. 

## 5. Inverted index vs. linear scan
<!-- Your timing table at 100 / 1,000 / 5,000 documents, and what the trend
     shows. -->
Each value averages 50 two word queries over 8-word document. the index matched linear search on every query.
| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 |0.0005 |0.05|
| 1,000 | 0.003|0.56 |
| 5,000 |0.010 |2.7 – 3.3 |

Form 100 to 5000 docs, the linear scan became way slower because it reread every document everythime it scans. The indx in the other hand, slowed susbtancially less. This is because it only walks through the posting lists of the query words. 

## 6. Threat model
<!-- 3–5 sentences: what does the default policy chain defend against, and
     what does it NOT? (Hint: python3 is on the allowlist.) -->
Default policy protects against command chaining and redirection ";", "|", "&", backticks, "$", ">", "<", rm -rf and sudo, any program not on the allowlist, and runaway loops through the rate limit. Allowed programs like pyhon3 need a confirmation before running, and its audited. 


## 7. What I would design differently
This time around, I believe the spec actually was really helpful and the clues in the clues in the code are also really helpful. My main critisms is how dense code is in the given starter and how complex it is. I had a lot of trouble undestanding the given test statements because of this. 