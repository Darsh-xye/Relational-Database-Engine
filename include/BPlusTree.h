#pragma once
#include <iostream>
#include <vector>
#include <algorithm>
#include <queue>

template <typename K, typename V>
class BPlusTree {
public:
    class Node {
    public:
        bool isLeaf;
        std::vector<K> keys;
        Node(bool leaf) : isLeaf(leaf) {}
        virtual ~Node() = default;
    };

    class InternalNode : public Node {
    public:
        std::vector<Node*> children;
        InternalNode() : Node(false) {}
    };

    class LeafNode : public Node {
    public:
        std::vector<V> values;
        LeafNode* next;
        LeafNode() : Node(true), next(nullptr) {}
    };

private:
    Node* root;
    size_t order;

    // Inserts a separator key and a new child into an internal node.
    // `path` holds the internal nodes from the root down to this node,
    // so the parent is found in O(1) instead of searching the whole tree.
    void insertInternal(K key, std::vector<InternalNode*>& path, Node* child) {
        InternalNode* internalNode = path.back();
        path.pop_back();

        size_t insertPos = std::upper_bound(internalNode->keys.begin(), internalNode->keys.end(), key) - internalNode->keys.begin();
        internalNode->keys.insert(internalNode->keys.begin() + insertPos, key);
        internalNode->children.insert(internalNode->children.begin() + insertPos + 1, child);

        if (internalNode->keys.size() == order) {
            InternalNode* newInternal = new InternalNode();
            size_t splitIndex = order / 2;
            K upKey = internalNode->keys[splitIndex];

            for (size_t i = splitIndex + 1; i < internalNode->keys.size(); ++i) {
                newInternal->keys.push_back(internalNode->keys[i]);
            }
            for (size_t i = splitIndex + 1; i < internalNode->children.size(); ++i) {
                newInternal->children.push_back(internalNode->children[i]);
            }

            internalNode->keys.resize(splitIndex);
            internalNode->children.resize(splitIndex + 1);

            if (path.empty()) {
                // This node was the root: grow the tree by one level
                InternalNode* newRoot = new InternalNode();
                newRoot->keys.push_back(upKey);
                newRoot->children.push_back(internalNode);
                newRoot->children.push_back(newInternal);
                root = newRoot;
            } else {
                insertInternal(upKey, path, newInternal);
            }
        }
    }

    void cleanUp(Node* cursor) {
        if (cursor != nullptr) {
            if (!cursor->isLeaf) {
                InternalNode* internalNode = static_cast<InternalNode*>(cursor);
                for (Node* child : internalNode->children) {
                    cleanUp(child);
                }
            }
            delete cursor;
        }
    }

public:
    BPlusTree(size_t _order) : root(nullptr), order(_order) {}
    ~BPlusTree() { if (root) cleanUp(root); }

    void insert(K key, const V& value) {
        if (root == nullptr) {
            root = new LeafNode();
            LeafNode* leafNode = static_cast<LeafNode*>(root);
            leafNode->keys.push_back(key);
            leafNode->values.push_back(value);
        } else {
            // Walk down to the leaf, remembering the path for splits
            Node* cursor = root;
            std::vector<InternalNode*> path;
            while (!cursor->isLeaf) {
                InternalNode* internalNode = static_cast<InternalNode*>(cursor);
                path.push_back(internalNode);
                int idx = std::upper_bound(internalNode->keys.begin(), internalNode->keys.end(), key) - internalNode->keys.begin();
                cursor = internalNode->children[idx];
            }
            LeafNode* leafNode = static_cast<LeafNode*>(cursor);
            size_t insertPos = std::upper_bound(leafNode->keys.begin(), leafNode->keys.end(), key) - leafNode->keys.begin();
            leafNode->keys.insert(leafNode->keys.begin() + insertPos, key);
            leafNode->values.insert(leafNode->values.begin() + insertPos, value);
            
            if (leafNode->keys.size() == order) {
                LeafNode* newLeaf = new LeafNode();
                size_t splitIndex = (order + 1) / 2;
                
                for (size_t i = splitIndex; i < leafNode->keys.size(); ++i) {
                    newLeaf->keys.push_back(leafNode->keys[i]);
                    newLeaf->values.push_back(leafNode->values[i]);
                }
                
                leafNode->keys.resize(splitIndex);
                leafNode->values.resize(splitIndex);
                
                newLeaf->next = leafNode->next;
                leafNode->next = newLeaf;
                
                if (cursor == root) {
                    InternalNode* newRoot = new InternalNode();
                    newRoot->keys.push_back(newLeaf->keys[0]);
                    newRoot->children.push_back(leafNode);
                    newRoot->children.push_back(newLeaf);
                    root = newRoot;
                } else {
                    insertInternal(newLeaf->keys[0], path, newLeaf);
                }
            }
        }
    }

    // Returns the leaf where `key` is, or would be, stored (nullptr if empty)
    LeafNode* findLeaf(K key) const {
        if (root == nullptr) return nullptr;
        Node* cursor = root;
        while (!cursor->isLeaf) {
            InternalNode* internalNode = static_cast<InternalNode*>(cursor);
            size_t idx = std::upper_bound(internalNode->keys.begin(), internalNode->keys.end(), key) - internalNode->keys.begin();
            cursor = internalNode->children[idx];
        }
        return static_cast<LeafNode*>(cursor);
    }

    // Returns the leftmost leaf; following `next` from it visits every key in order
    LeafNode* firstLeaf() const {
        if (root == nullptr) return nullptr;
        Node* cursor = root;
        while (!cursor->isLeaf) {
            cursor = static_cast<InternalNode*>(cursor)->children[0];
        }
        return static_cast<LeafNode*>(cursor);
    }

    bool search(K key, V& outValue) const {
        LeafNode* leafNode = findLeaf(key);
        if (leafNode == nullptr) return false;
        for (size_t i = 0; i < leafNode->keys.size(); ++i) {
            if (leafNode->keys[i] == key) {
                outValue = leafNode->values[i];
                return true;
            }
        }
        return false;
    }
};
