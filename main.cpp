#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <fstream>
#include <string>
#include <climits>
using namespace std;

static const int BLOCK_SIZE = 4096;
static const int KEY_IDX_SIZE = 64;
static const int MAXL = 60;          // max entries per leaf
static const int MAXM = 56;          // max keys per internal node
static const int MINL = (MAXL + 1) / 2;   // 30
static const int MINM = (MAXM + 1) / 2;   // 28
static const int MAGIC = 0x42505431;      // "BPT1"

struct Key {
    char idx[KEY_IDX_SIZE];
    int  val;
};

struct Leaf {
    int is_leaf;       // = 1
    int n;
    int next;          // next leaf block number, -1 if none
    Key keys[MAXL];
};

struct Internal {
    int is_leaf;       // = 0
    int n;             // number of keys
    int child[MAXM + 1];
    Key keys[MAXM];
};

struct Block {
    char data[BLOCK_SIZE];
};

struct Header {
    int magic;
    int root;
    int free_head;
    int num_blocks;
};

static_assert(sizeof(Leaf) <= BLOCK_SIZE, "Leaf too big");
static_assert(sizeof(Internal) <= BLOCK_SIZE, "Internal too big");

static inline int keycmp(const Key& a, const Key& b) {
    int c = memcmp(a.idx, b.idx, KEY_IDX_SIZE);
    if (c) return c;
    if (a.val < b.val) return -1;
    if (a.val > b.val) return 1;
    return 0;
}

class BPT {
public:
    BPT(const string& fn) : filename(fn) {
        file.open(fn, ios::in | ios::out | ios::binary);
        bool exists = file.is_open();
        if (!exists) {
            file.clear();
            file.open(fn, ios::out | ios::binary);
            file.close();
            file.open(fn, ios::in | ios::out | ios::binary);
        }
        Header h;
        file.seekg(0);
        file.read((char*)&h, sizeof(h));
        file.clear();
        if (exists && (int)file.gcount() == (int)sizeof(h) && h.magic == MAGIC) {
            root = h.root;
            free_head = h.free_head;
            num_blocks = h.num_blocks;
        } else {
            root = -1;
            free_head = -1;
            num_blocks = 1; // block 0 reserved for header
        }
        cache.reserve(13000);
        cache.resize(num_blocks);
        cached.resize(num_blocks, 0);
        dirty.resize(num_blocks, 0);
    }

    ~BPT() { flush(); }

    void flush() {
        Header h;
        h.magic = MAGIC;
        h.root = root;
        h.free_head = free_head;
        h.num_blocks = num_blocks;
        file.seekp(0);
        file.write((char*)&h, sizeof(h));
        for (int b = 1; b < num_blocks; b++) {
            if (dirty[b]) {
                file.seekp((long long)b * BLOCK_SIZE);
                file.write(cache[b].data, BLOCK_SIZE);
                dirty[b] = 0;
            }
        }
        file.flush();
    }

    void insert(const Key& k) {
        if (root == -1) {
            int b = alloc();
            Block& blk = getBlock(b);
            Leaf* L = (Leaf*)blk.data;
            L->is_leaf = 1;
            L->n = 1;
            L->keys[0] = k;
            L->next = -1;
            root = b;
            dirty[b] = 1;
            return;
        }
        Key upKey;
        int upBlock;
        if (insertRec(root, k, upKey, upBlock)) {
            int newRoot = alloc();
            Block& blk = getBlock(newRoot);
            Internal* I = (Internal*)blk.data;
            I->is_leaf = 0;
            I->n = 1;
            I->keys[0] = upKey;
            I->child[0] = root;
            I->child[1] = upBlock;
            root = newRoot;
            dirty[newRoot] = 1;
        }
    }

    void remove(const Key& k) {
        if (root == -1) return;
        deleteRec(root, k);
        Block& blk = getBlock(root);
        if (((Leaf*)blk.data)->is_leaf) {
            Leaf* L = (Leaf*)blk.data;
            if (L->n == 0) {
                freeBlock(root);
                root = -1;
            }
        } else {
            Internal* I = (Internal*)blk.data;
            if (I->n == 0) {
                int newRoot = I->child[0];
                freeBlock(root);
                root = newRoot;
            }
        }
    }

    // Returns true if any value found; writes directly to output buffer via callback
    bool find(const char* idx) {
        if (root == -1) return false;
        char searchIdx[KEY_IDX_SIZE];
        memset(searchIdx, 0, KEY_IDX_SIZE);
        strncpy(searchIdx, idx, KEY_IDX_SIZE);
        Key searchKey;
        memset(searchKey.idx, 0, KEY_IDX_SIZE);
        strncpy(searchKey.idx, idx, KEY_IDX_SIZE);
        searchKey.val = INT_MIN;

        int blocknum = root;
        while (true) {
            Block& blk = getBlock(blocknum);
            if (((Leaf*)blk.data)->is_leaf) break;
            Internal* I = (Internal*)blk.data;
            int i = 0;
            while (i < I->n && keycmp(I->keys[i], searchKey) <= 0) i++;
            blocknum = I->child[i];
        }
        bool found = false;
        while (blocknum != -1) {
            Block& blk = getBlock(blocknum);
            Leaf* L = (Leaf*)blk.data;
            bool stop = false;
            for (int j = 0; j < L->n; j++) {
                int c = memcmp(L->keys[j].idx, searchIdx, KEY_IDX_SIZE);
                if (c == 0) {
                    if (found) pc(' ');
                    writeInt(L->keys[j].val);
                    found = true;
                } else if (c > 0) {
                    stop = true;
                    break;
                }
            }
            if (stop) break;
            blocknum = L->next;
        }
        return found;
    }

    // output helpers
    char obuf[1 << 16];
    int opos = 0;
    inline void flushOut() { fwrite(obuf, 1, opos, stdout); opos = 0; }
    inline void pc(char c) { if (opos == (1 << 16)) flushOut(); obuf[opos++] = c; }
    inline void writeInt(int x) {
        if (x == 0) { pc('0'); return; }
        if (x < 0) { pc('-'); x = -x; }
        char tmp[12];
        int t = 0;
        while (x) { tmp[t++] = '0' + x % 10; x /= 10; }
        while (t) pc(tmp[--t]);
    }
    inline void writeStr(const char* s) { while (*s) pc(*s++); }

private:
    string filename;
    fstream file;
    vector<Block> cache;
    vector<char> cached;
    vector<char> dirty;
    int num_blocks;
    int root;
    int free_head;

    Block& getBlock(int b) {
        if (!cached[b]) {
            file.seekg((long long)b * BLOCK_SIZE);
            file.read(cache[b].data, BLOCK_SIZE);
            if ((int)file.gcount() < BLOCK_SIZE) {
                memset(cache[b].data + file.gcount(), 0, BLOCK_SIZE - file.gcount());
            }
            cached[b] = 1;
        }
        return cache[b];
    }

    int alloc() {
        int b;
        if (free_head != -1) {
            b = free_head;
            Block& blk = getBlock(b);
            int nxt;
            memcpy(&nxt, blk.data, sizeof(int));
            free_head = nxt;
            memset(blk.data, 0, BLOCK_SIZE);
        } else {
            b = num_blocks++;
            cache.resize(num_blocks);
            cached.resize(num_blocks, 0);
            dirty.resize(num_blocks, 0);
            cached[b] = 1;
            // cache[b] zero-initialized by resize
        }
        dirty[b] = 1;
        return b;
    }

    void freeBlock(int b) {
        Block& blk = getBlock(b);
        memset(blk.data, 0, BLOCK_SIZE);
        int nxt = free_head;
        memcpy(blk.data, &nxt, sizeof(int));
        free_head = b;
        dirty[b] = 1;
    }

    bool insertRec(int blocknum, const Key& k, Key& upKey, int& upBlock) {
        Block& blk = getBlock(blocknum);
        if (((Leaf*)blk.data)->is_leaf) {
            Leaf* L = (Leaf*)blk.data;
            int i = 0;
            while (i < L->n && keycmp(L->keys[i], k) < 0) i++;
            if (i < L->n && keycmp(L->keys[i], k) == 0) return false; // duplicate
            if (L->n < MAXL) {
                memmove(&L->keys[i + 1], &L->keys[i], (size_t)(L->n - i) * sizeof(Key));
                L->keys[i] = k;
                L->n++;
                dirty[blocknum] = 1;
                return false;
            }
            // split leaf
            Key tmp[MAXL + 1];
            memcpy(tmp, L->keys, (size_t)i * sizeof(Key));
            tmp[i] = k;
            memcpy(&tmp[i + 1], &L->keys[i], (size_t)(L->n - i) * sizeof(Key));
            int total = MAXL + 1;
            int leftCount = total / 2;   // 30
            int rightCount = total - leftCount; // 31
            memcpy(L->keys, tmp, (size_t)leftCount * sizeof(Key));
            L->n = leftCount;
            dirty[blocknum] = 1;
            int newB = alloc();
            Block& rblk = getBlock(newB);
            Leaf* R = (Leaf*)rblk.data;
            R->is_leaf = 1;
            R->n = rightCount;
            memcpy(R->keys, &tmp[leftCount], (size_t)rightCount * sizeof(Key));
            R->next = L->next;
            L->next = newB;
            upKey = R->keys[0];
            upBlock = newB;
            dirty[newB] = 1;
            return true;
        } else {
            Internal* I = (Internal*)blk.data;
            int i = 0;
            while (i < I->n && keycmp(I->keys[i], k) <= 0) i++;
            Key childUpKey;
            int childUpBlock;
            bool childSplit = insertRec(I->child[i], k, childUpKey, childUpBlock);
            if (!childSplit) return false;
            if (I->n < MAXM) {
                memmove(&I->keys[i + 1], &I->keys[i], (size_t)(I->n - i) * sizeof(Key));
                memmove(&I->child[i + 2], &I->child[i + 1], (size_t)(I->n - i) * sizeof(int));
                I->keys[i] = childUpKey;
                I->child[i + 1] = childUpBlock;
                I->n++;
                dirty[blocknum] = 1;
                return false;
            }
            // split internal
            Key tmpKeys[MAXM + 1];
            int tmpChild[MAXM + 2];
            memcpy(tmpKeys, I->keys, (size_t)i * sizeof(Key));
            tmpKeys[i] = childUpKey;
            memcpy(&tmpKeys[i + 1], &I->keys[i], (size_t)(I->n - i) * sizeof(Key));
            memcpy(tmpChild, I->child, (size_t)(i + 1) * sizeof(int));
            tmpChild[i + 1] = childUpBlock;
            memcpy(&tmpChild[i + 2], &I->child[i + 1], (size_t)(I->n - i) * sizeof(int));
            int total = MAXM + 1;   // 57
            int mid = total / 2;     // 28
            int leftCount = mid;      // 28
            int rightCount = total - mid - 1; // 28
            memcpy(I->keys, tmpKeys, (size_t)leftCount * sizeof(Key));
            memcpy(I->child, tmpChild, (size_t)(leftCount + 1) * sizeof(int));
            I->n = leftCount;
            dirty[blocknum] = 1;
            upKey = tmpKeys[mid];
            int newB = alloc();
            Block& rblk = getBlock(newB);
            Internal* R = (Internal*)rblk.data;
            R->is_leaf = 0;
            R->n = rightCount;
            memcpy(R->keys, &tmpKeys[mid + 1], (size_t)rightCount * sizeof(Key));
            memcpy(R->child, &tmpChild[mid + 1], (size_t)(rightCount + 1) * sizeof(int));
            upBlock = newB;
            dirty[newB] = 1;
            return true;
        }
    }

    void deleteRec(int blocknum, const Key& k) {
        Block& blk = getBlock(blocknum);
        if (((Leaf*)blk.data)->is_leaf) {
            Leaf* L = (Leaf*)blk.data;
            int i = 0;
            while (i < L->n && keycmp(L->keys[i], k) < 0) i++;
            if (i < L->n && keycmp(L->keys[i], k) == 0) {
                memmove(&L->keys[i], &L->keys[i + 1], (size_t)(L->n - i - 1) * sizeof(Key));
                L->n--;
                dirty[blocknum] = 1;
            }
            return;
        }
        Internal* I = (Internal*)blk.data;
        int i = 0;
        while (i < I->n && keycmp(I->keys[i], k) <= 0) i++;
        int childBlock = I->child[i];
        deleteRec(childBlock, k);
        Block& cblk = getBlock(childBlock);
        if (((Leaf*)cblk.data)->is_leaf) {
            Leaf* C = (Leaf*)cblk.data;
            if (C->n >= MINL) return;
            // borrow from left
            if (i > 0) {
                int leftBlock = I->child[i - 1];
                Leaf* Lsib = (Leaf*)getBlock(leftBlock).data;
                if (Lsib->n > MINL) {
                    memmove(&C->keys[1], &C->keys[0], (size_t)C->n * sizeof(Key));
                    C->keys[0] = Lsib->keys[Lsib->n - 1];
                    C->n++;
                    Lsib->n--;
                    I->keys[i - 1] = C->keys[0];
                    dirty[childBlock] = dirty[leftBlock] = dirty[blocknum] = 1;
                    return;
                }
            }
            // borrow from right
            if (i < I->n) {
                int rightBlock = I->child[i + 1];
                Leaf* Rsib = (Leaf*)getBlock(rightBlock).data;
                if (Rsib->n > MINL) {
                    C->keys[C->n] = Rsib->keys[0];
                    C->n++;
                    memmove(&Rsib->keys[0], &Rsib->keys[1], (size_t)(Rsib->n - 1) * sizeof(Key));
                    Rsib->n--;
                    I->keys[i] = Rsib->keys[0];
                    dirty[childBlock] = dirty[rightBlock] = dirty[blocknum] = 1;
                    return;
                }
            }
            // merge
            if (i > 0) {
                int leftBlock = I->child[i - 1];
                Leaf* Lsib = (Leaf*)getBlock(leftBlock).data;
                memcpy(&Lsib->keys[Lsib->n], C->keys, (size_t)C->n * sizeof(Key));
                Lsib->n += C->n;
                Lsib->next = C->next;
                freeBlock(childBlock);
                memmove(&I->keys[i - 1], &I->keys[i], (size_t)(I->n - i) * sizeof(Key));
                memmove(&I->child[i], &I->child[i + 1], (size_t)(I->n - i) * sizeof(int));
                I->n--;
                dirty[leftBlock] = dirty[blocknum] = 1;
            } else {
                int rightBlock = I->child[i + 1];
                Leaf* Rsib = (Leaf*)getBlock(rightBlock).data;
                memcpy(&C->keys[C->n], Rsib->keys, (size_t)Rsib->n * sizeof(Key));
                C->n += Rsib->n;
                C->next = Rsib->next;
                freeBlock(rightBlock);
                memmove(&I->keys[i], &I->keys[i + 1], (size_t)(I->n - i - 1) * sizeof(Key));
                memmove(&I->child[i + 1], &I->child[i + 2], (size_t)(I->n - i - 1) * sizeof(int));
                I->n--;
                dirty[childBlock] = dirty[blocknum] = 1;
            }
        } else {
            Internal* C = (Internal*)cblk.data;
            if (C->n >= MINM) return;
            // borrow from left
            if (i > 0) {
                int leftBlock = I->child[i - 1];
                Internal* Lsib = (Internal*)getBlock(leftBlock).data;
                if (Lsib->n > MINM) {
                    memmove(&C->keys[1], &C->keys[0], (size_t)C->n * sizeof(Key));
                    memmove(&C->child[1], &C->child[0], (size_t)(C->n + 1) * sizeof(int));
                    C->keys[0] = I->keys[i - 1];
                    C->child[0] = Lsib->child[Lsib->n];
                    I->keys[i - 1] = Lsib->keys[Lsib->n - 1];
                    C->n++;
                    Lsib->n--;
                    dirty[childBlock] = dirty[leftBlock] = dirty[blocknum] = 1;
                    return;
                }
            }
            // borrow from right
            if (i < I->n) {
                int rightBlock = I->child[i + 1];
                Internal* Rsib = (Internal*)getBlock(rightBlock).data;
                if (Rsib->n > MINM) {
                    C->keys[C->n] = I->keys[i];
                    C->child[C->n + 1] = Rsib->child[0];
                    I->keys[i] = Rsib->keys[0];
                    C->n++;
                    memmove(&Rsib->keys[0], &Rsib->keys[1], (size_t)(Rsib->n - 1) * sizeof(Key));
                    memmove(&Rsib->child[0], &Rsib->child[1], (size_t)Rsib->n * sizeof(int));
                    Rsib->n--;
                    dirty[childBlock] = dirty[rightBlock] = dirty[blocknum] = 1;
                    return;
                }
            }
            // merge
            if (i > 0) {
                int leftBlock = I->child[i - 1];
                Internal* Lsib = (Internal*)getBlock(leftBlock).data;
                Lsib->keys[Lsib->n] = I->keys[i - 1];
                Lsib->n++;
                memcpy(&Lsib->keys[Lsib->n], C->keys, (size_t)C->n * sizeof(Key));
                memcpy(&Lsib->child[Lsib->n], C->child, (size_t)(C->n + 1) * sizeof(int));
                Lsib->n += C->n;
                freeBlock(childBlock);
                memmove(&I->keys[i - 1], &I->keys[i], (size_t)(I->n - i) * sizeof(Key));
                memmove(&I->child[i], &I->child[i + 1], (size_t)(I->n - i) * sizeof(int));
                I->n--;
                dirty[leftBlock] = dirty[blocknum] = 1;
            } else {
                int rightBlock = I->child[i + 1];
                Internal* Rsib = (Internal*)getBlock(rightBlock).data;
                C->keys[C->n] = I->keys[i];
                C->n++;
                memcpy(&C->keys[C->n], Rsib->keys, (size_t)Rsib->n * sizeof(Key));
                memcpy(&C->child[C->n], Rsib->child, (size_t)(Rsib->n + 1) * sizeof(int));
                C->n += Rsib->n;
                freeBlock(rightBlock);
                memmove(&I->keys[i], &I->keys[i + 1], (size_t)(I->n - i - 1) * sizeof(Key));
                memmove(&I->child[i + 1], &I->child[i + 2], (size_t)(I->n - i - 1) * sizeof(int));
                I->n--;
                dirty[childBlock] = dirty[blocknum] = 1;
            }
        }
    }
};

// ---------- fast input ----------
static const int IBUFSZ = 1 << 16;
static char ibuf[IBUFSZ];
static int ipos = 0, ilen = 0;
static inline int gc() {
    if (ipos == ilen) {
        ilen = (int)fread(ibuf, 1, IBUFSZ, stdin);
        ipos = 0;
        if (ilen == 0) return -1;
    }
    return ibuf[ipos++];
}
static inline bool readWord(char* buf, int maxLen) {
    int c;
    do { c = gc(); } while (c != -1 && (c == ' ' || c == '\n' || c == '\r' || c == '\t'));
    if (c == -1) return false;
    int len = 0;
    while (c != -1 && c != ' ' && c != '\n' && c != '\r' && c != '\t') {
        if (len < maxLen - 1) buf[len++] = (char)c;
        c = gc();
    }
    buf[len] = '\0';
    return true;
}
static inline bool readInt(int& x) {
    int c;
    do { c = gc(); } while (c != -1 && (c == ' ' || c == '\n' || c == '\r' || c == '\t'));
    if (c == -1) return false;
    bool neg = false;
    if (c == '-') { neg = true; c = gc(); }
    else if (c == '+') { c = gc(); }
    x = 0;
    while (c != -1 && c >= '0' && c <= '9') {
        x = x * 10 + (c - '0');
        c = gc();
    }
    if (neg) x = -x;
    return true;
}

int main() {
    BPT bpt("file_storage_bpt.db");
    int n;
    if (!readInt(n)) {
        bpt.flushOut();
        return 0;
    }
    char cmd[16];
    char idx[128];
    for (int i = 0; i < n; i++) {
        if (!readWord(cmd, 16)) break;
        if (!readWord(idx, 128)) break;
        if (cmd[0] == 'f') { // find
            bool found = bpt.find(idx);
            if (!found) bpt.writeStr("null");
            bpt.pc('\n');
        } else {
            int val;
            readInt(val);
            Key k;
            memset(k.idx, 0, KEY_IDX_SIZE);
            strncpy(k.idx, idx, KEY_IDX_SIZE);
            k.val = val;
            if (cmd[0] == 'i') bpt.insert(k);
            else bpt.remove(k);
        }
    }
    bpt.flushOut();
    return 0;
}
