// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"
#include <utility>

void MemoryIndex::destroy(Node* n){
    if (n== nullptr){
        return;
    }

    destroy(n->left);
    destroy(n->right);
    delete n;
}

std::size_t MemoryIndex::height_of(const Node* n) {
    if(n== nullptr){
        return 0;
    }
    //recursion :)
    std::size_t leftHeight = height_of(n->left);
    std::size_t rightHeight = height_of(n->right);

    if (leftHeight > rightHeight) {
        return 1+leftHeight;
    }

    return 1 + rightHeight;
}

void MemoryIndex::in_order(const Node* n, const std::function<void(const MemoryRecord&)>& fn) {
    if (n == nullptr) {
        return;}

    in_order(n->left, fn);
    fn(n->rec);
    in_order(n->right, fn);
}

void MemoryIndex::replace_child(Node* parent, Node* oldChild, Node* newChild) {
    if (parent== nullptr){//root
        root_ = newChild;
    } else if (parent->left == oldChild){// oldChild on parents left
        parent->left = newChild;
    } 
    else {// old child on the parents right
        parent->right = newChild;
    }
} 


MemoryIndex::~MemoryIndex() {
    // TODO: free every node (post-order: both children before the node).
    destroy(root_);
}

bool MemoryIndex::insert(MemoryRecord rec) {
    // TODO: walk down from root_ (smaller ids left, larger right). Equal id:
    // return false and change nothing. Otherwise attach a new Node where the
    // walk fell off the tree, ++count_, return true.
    // Clue: memory ids arrive as 1, 2, 3, ..., so the tree is one long right
    // spine. A loop handles 5,000 nodes easily; so does recursion.
    if (root_==nullptr){//empty tree
        Node* n = new Node;
        n->rec = std::move(rec);

        root_= n;
        count_++;
        return true;
    }

    Node* cur= root_;

    while(true){
        if(rec.id== cur->rec.id){//no duplicates allowed
            return false;
        }

        if(rec.id<cur->rec.id){//smaller then go left
            if (cur->left ==nullptr){
                Node* n = new Node;
                n->rec = std::move(rec);

                cur->left = n;
                count_++;
                return true;

            }
            cur = cur->left;
        } else {//bigger go right
            if (cur->right == nullptr){
                Node* n = new Node;
                n->rec = std::move(rec);
                
                cur->right = n;
                count_++;
                return true;

            }
            cur = cur->right;

        }

        cur = cur->right;
    }
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    // TODO
    Node* cur = root_;

    while (cur!= nullptr) {
        if (id == cur->rec.id) {
            return &cur->rec;
        }

        if (id < cur->rec.id) {//smaller then go left
            cur = cur->left;
        }
        else {//larger then go right
            cur = cur->right;
        }
    }

    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    // TODO: leaf, one child, two children (use the in-order successor or
    // predecessor). Spec Appendix C draws all three.
    // Clue: the successor (leftmost node of the right subtree) has no left
    // child but MAY have a right child: that child takes its place.
    // Clue: --count_ exactly once per successful remove. Counting inside
    // the helper AND here double-counts the two-children case.
    // Clue: when the removed node is the root, root_ itself must change.
    Node* parent = nullptr;
    Node* cur = root_;

    //find the nodes parent';
    while (cur!= nullptr){
        if (id == cur->rec.id){
            break;
        }
        parent = cur;

        if (id<cur->rec.id){
            cur = cur->left;
        } else {
            cur = cur->right;
        }
    }

    if(cur== nullptr){//not in the tree
        return false;
    }

    if (cur->left == nullptr&& cur->right==nullptr){//leaf
        replace_child(parent, cur, nullptr);
        delete cur;
    }else if(cur->left ==nullptr){//only right child
        replace_child(parent, cur, cur->right);
        delete cur;
    }else if(cur->right == nullptr){//only left child
        replace_child(parent, cur, cur->left);
        delete cur;
    }
    else{//two children
        Node* succParent = cur;
        Node* succ = cur->right;

        while (succ->left != nullptr){
            succParent = succ;
            succ= succ->left;
        }

        cur->rec = std::move(succ->rec);
        replace_child(succParent, succ, succ->right);
        delete succ;
    }

    count_--;
    return true;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    // TODO: empty tree = 0, one node = 1, otherwise 1 + the taller child.
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    // TODO: left subtree, then fn(node->rec), then right subtree.
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    // TODO
    // Clue: after freeing the nodes, set root_ = nullptr and count_ = 0, or
    // the destructor frees them a second time.

    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}
