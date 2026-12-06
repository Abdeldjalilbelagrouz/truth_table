#pragma once
#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace tt {

inline constexpr char32_t OP_NOT = 0x00AC;    // ¬
inline constexpr char32_t OP_AND = 0x2227;    // ∧
inline constexpr char32_t OP_OR = 0x2228;     // ∨
inline constexpr char32_t OP_XOR = 0x2295;    // ⊕
inline constexpr char32_t OP_XNOR = 0x2261;   // ≡
inline constexpr char32_t OP_NAND = 0x2191;   // ↑
inline constexpr char32_t OP_NOR = 0x2193;    // ↓
inline constexpr char32_t OP_IMPL = 0x2192;   // →  (a -> b : if a then b)
inline constexpr char32_t OP_RIMPL = 0x2190;  // ←  (a <- b : if b then a)

inline constexpr char32_t VARS[4] = {U'x', U'y', U'z', U'm'};

inline std::string utf8(char32_t c) {
    std::string s;
    if (c < 0x80) {
        s += char(c);
    } else if (c < 0x800) {
        s += char(0xC0 | (c >> 6));
        s += char(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        s += char(0xE0 | (c >> 12));
        s += char(0x80 | ((c >> 6) & 0x3F));
        s += char(0x80 | (c & 0x3F));
    } else {
        s += char(0xF0 | (c >> 18));
        s += char(0x80 | ((c >> 12) & 0x3F));
        s += char(0x80 | ((c >> 6) & 0x3F));
        s += char(0x80 | (c & 0x3F));
    }
    return s;
}

inline bool isBinOp(char32_t c) {
    return c == OP_AND || c == OP_OR || c == OP_XOR || c == OP_XNOR || c == OP_NAND || c == OP_NOR ||
           c == OP_IMPL || c == OP_RIMPL;
}

inline int levelOfOp(char32_t c) {
    if (c == OP_NOT) return 1;
    if (c == OP_AND) return 2;
    if (c == OP_OR) return 3;
    return 4;
}

inline int applyOp(char32_t op, int a, int b) {
    switch (op) {
        case OP_AND: return a & b;
        case OP_OR: return a | b;
        case OP_XOR: return a ^ b;
        case OP_XNOR: return 1 ^ (a ^ b);
        case OP_NAND: return 1 ^ (a & b);
        case OP_NOR: return 1 ^ (a | b);
        case OP_IMPL: return (1 ^ a) | b;
        case OP_RIMPL: return a | (1 ^ b);
    }
    return 0;
}

// ------------------------------------------------------------------ AST
struct Node {
    int kind = 0;  // 0 = variable, 1 = NOT, 2 = binary
    char32_t op = 0;
    int var = -1;
    int a = -1, b = -1;  // children
    int pos = 0;         // position in the text (used for left-to-right order)
};

struct Ast {
    std::vector<Node> nodes;  // children always have a smaller index than their parent
    int root = -1;
};

// ------------------------------------------------------------------ parser
class Parser {
public:
    Parser(const std::u32string& text, int nvars) : text_(text), n_(nvars) {}

    bool run(Ast& ast, std::string& err) {
        if (!lex()) {
            err = err_;
            return false;
        }
        if (toks_.empty()) {
            err = "Enter a formula.";
            return false;
        }
        int root = level4();
        if (ok_ && p_ < toks_.size()) {
            const Tok& t = toks_[p_];
            if (t.k == RP)
                fail("')' without a matching '(' at position " + std::to_string(t.pos + 1) + ".");
            else
                fail("An operator is missing before '" + utf8(t.ch) + "' at position " +
                     std::to_string(t.pos + 1) + ".");
        }
        if (!ok_) {
            err = err_;
            return false;
        }
        ast_.root = root;
        ast = ast_;
        return true;
    }

private:
    enum { VAR = 0, OP = 1, LP = 2, RP = 3 };
    struct Tok {
        int k;
        char32_t ch;
        int var;
        int pos;
    };

    bool lex() {
        for (size_t i = 0; i < text_.size(); ++i) {
            char32_t c = text_[i];
            if (c == U' ' || c == U'\t') continue;
            int v = -1;
            for (int j = 0; j < n_; ++j)
                if (c == VARS[j]) v = j;
            if (v >= 0)
                toks_.push_back({VAR, c, v, int(i)});
            else if (c == U'(')
                toks_.push_back({LP, c, -1, int(i)});
            else if (c == U')')
                toks_.push_back({RP, c, -1, int(i)});
            else if (c == OP_NOT || isBinOp(c))
                toks_.push_back({OP, c, -1, int(i)});
            else {
                err_ = "Symbol not allowed: '" + utf8(c) + "' at position " + std::to_string(i + 1) + ".";
                return false;
            }
        }
        return true;
    }

    void fail(const std::string& m) {
        if (ok_) {
            ok_ = false;
            err_ = m;
        }
    }

    bool peekOp(int lvl) const {
        return p_ < toks_.size() && toks_[p_].k == OP && isBinOp(toks_[p_].ch) &&
               levelOfOp(toks_[p_].ch) == lvl;
    }

    int mkVar(const Tok& t) {
        Node n;
        n.kind = 0;
        n.var = t.var;
        n.pos = t.pos;
        ast_.nodes.push_back(n);
        return int(ast_.nodes.size()) - 1;
    }
    int mkNot(const Tok& t, int c) {
        Node n;
        n.kind = 1;
        n.op = OP_NOT;
        n.a = c;
        n.pos = t.pos;
        ast_.nodes.push_back(n);
        return int(ast_.nodes.size()) - 1;
    }
    int mkBin(const Tok& t, int l, int r) {
        Node n;
        n.kind = 2;
        n.op = t.ch;
        n.a = l;
        n.b = r;
        n.pos = t.pos;
        ast_.nodes.push_back(n);
        return int(ast_.nodes.size()) - 1;
    }

    // priority 4 : XOR, XNOR, NAND, NOR, ->, <-  (left to right)
    int level4() {
        int l = level3();
        while (ok_ && peekOp(4)) {
            Tok t = toks_[p_++];
            int r = level3();
            if (!ok_) break;
            l = mkBin(t, l, r);
        }
        return l;
    }
    // priority 3 : OR
    int level3() {
        int l = level2();
        while (ok_ && peekOp(3)) {
            Tok t = toks_[p_++];
            int r = level2();
            if (!ok_) break;
            l = mkBin(t, l, r);
        }
        return l;
    }
    // priority 2 : AND
    int level2() {
        int l = level1();
        while (ok_ && peekOp(2)) {
            Tok t = toks_[p_++];
            int r = level1();
            if (!ok_) break;
            l = mkBin(t, l, r);
        }
        return l;
    }
    // priority 1 : NOT
    int level1() {
        if (p_ < toks_.size() && toks_[p_].k == OP && toks_[p_].ch == OP_NOT) {
            Tok t = toks_[p_++];
            int c = level1();
            if (!ok_) return -1;
            return mkNot(t, c);
        }
        return primary();
    }
    int primary() {
        if (p_ >= toks_.size()) {
            fail("The formula ends unexpectedly: an operand is missing.");
            return -1;
        }
        Tok t = toks_[p_];
        if (t.k == VAR) {
            ++p_;
            return mkVar(t);
        }
        if (t.k == LP) {
            ++p_;
            int e = level4();
            if (!ok_) return -1;
            if (p_ >= toks_.size() || toks_[p_].k != RP) {
                fail("Missing ')' to close the '(' at position " + std::to_string(t.pos + 1) + ".");
                return -1;
            }
            ++p_;
            return e;
        }
        fail("An operand is expected at position " + std::to_string(t.pos + 1) + ", but found '" +
             utf8(t.ch) + "'.");
        return -1;
    }

    std::u32string text_;
    int n_;
    std::vector<Tok> toks_;
    size_t p_ = 0;
    bool ok_ = true;
    std::string err_;
    Ast ast_;
};

// ------------------------------------------------------------------ truth table
struct Table {
    int n = 0;
    std::vector<std::string> varNames;
    std::vector<std::string> titles;      // titles of the computed columns (UTF-8)
    std::vector<std::vector<int>> cols;   // cols[c][row]; cols.back() is F
};

inline Table makeEmptyTable(int n) {
    Table t;
    t.n = n;
    for (int i = 0; i < n; ++i) t.varNames.push_back(utf8(VARS[i]));
    return t;
}

// bits is read left to right = last row ... row 0 (agreed convention).
inline Table tableFromVector(const std::string& bits, int n) {
    Table t = makeEmptyTable(n);
    const int rows = 1 << n;
    std::vector<int> f(rows);
    for (int r = 0; r < rows; ++r) f[r] = bits[rows - 1 - r] - '0';
    t.titles.push_back("F");
    t.cols.push_back(f);
    return t;
}

inline bool buildTable(const std::u32string& text, int n, Table& out, std::string& err) {
    Ast ast;
    Parser parser(text, n);
    if (!parser.run(ast, err)) return false;

    const int rows = 1 << n;
    Table t = makeEmptyTable(n);

    // text of every node (children first: they have smaller indices)
    const int N = int(ast.nodes.size());
    std::vector<std::string> title(N);
    auto wrap = [&](int c) { return ast.nodes[c].kind == 2 ? "(" + title[c] + ")" : title[c]; };
    for (int i = 0; i < N; ++i) {
        const Node& nd = ast.nodes[i];
        if (nd.kind == 0)
            title[i] = utf8(VARS[nd.var]);
        else if (nd.kind == 1)
            title[i] = utf8(OP_NOT) + wrap(nd.a);
        else
            title[i] = wrap(nd.a) + " " + utf8(nd.op) + " " + wrap(nd.b);
    }

    auto eval = [&](auto&& self, int id, int row) -> int {
        const Node& nd = ast.nodes[id];
        if (nd.kind == 0) return (row >> (n - 1 - nd.var)) & 1;
        if (nd.kind == 1) return 1 ^ self(self, nd.a, row);
        return applyOp(nd.op, self(self, nd.a, row), self(self, nd.b, row));
    };

    const Node& rootNode = ast.nodes[ast.root];
    if (rootNode.kind == 0) {  // the formula is just a variable
        std::vector<int> f(rows);
        for (int r = 0; r < rows; ++r) f[r] = eval(eval, ast.root, r);
        t.titles.push_back("F");
        t.cols.push_back(f);
        out = t;
        return true;
    }

    // unique sub-expressions (same text = same column)
    struct Item {
        std::string key;
        int id;
        int level;
        int pos;
        std::vector<std::string> deps;
    };
    std::vector<Item> items;
    std::map<std::string, int> index;
    for (int i = 0; i < N; ++i) {
        const Node& nd = ast.nodes[i];
        if (nd.kind == 0) continue;
        auto it = index.find(title[i]);
        if (it != index.end()) {
            items[it->second].pos = std::min(items[it->second].pos, nd.pos);
            continue;
        }
        Item item;
        item.key = title[i];
        item.id = i;
        item.level = levelOfOp(nd.op);
        item.pos = nd.pos;
        if (ast.nodes[nd.a].kind != 0) item.deps.push_back(title[nd.a]);
        if (nd.kind == 2 && ast.nodes[nd.b].kind != 0) item.deps.push_back(title[nd.b]);
        index[item.key] = int(items.size());
        items.push_back(item);
    }

    // order: among the ready items take the highest priority, then the leftmost
    std::set<std::string> done;
    std::vector<bool> used(items.size(), false);
    std::vector<int> order;
    for (size_t step = 0; step < items.size(); ++step) {
        int best = -1;
        for (size_t i = 0; i < items.size(); ++i) {
            if (used[i]) continue;
            bool ready = true;
            for (const auto& d : items[i].deps)
                if (!done.count(d)) ready = false;
            if (!ready) continue;
            if (best < 0 || items[i].level < items[best].level ||
                (items[i].level == items[best].level && items[i].pos < items[best].pos))
                best = int(i);
        }
        used[best] = true;
        done.insert(items[best].key);
        order.push_back(best);
    }

    for (size_t k = 0; k < order.size(); ++k) {
        const Item& it = items[order[k]];
        std::vector<int> col(rows);
        for (int r = 0; r < rows; ++r) col[r] = eval(eval, it.id, r);
        t.titles.push_back(k + 1 == order.size() ? "F = " + it.key : it.key);
        t.cols.push_back(col);
    }
    out = t;
    return true;
}

// F column as a binary string, left to right = last row ... row 0
inline std::string vectorString(const Table& t) {
    const std::vector<int>& f = t.cols.back();
    std::string s;
    for (int r = int(f.size()) - 1; r >= 0; --r) s += char('0' + f[r]);
    return s;
}

// ------------------------------------------------------------------ SDNF / SKNF
// Row r is read as the binary tuple (x, y, z, m): x is the most significant bit.
inline int bitOfRow(int row, int n, int var) { return (row >> (n - 1 - var)) & 1; }

// SDNF: one minterm for every row where F = 1 (variable with value 0 is negated).
inline std::string sdnf(const Table& t) {
    const std::vector<int>& f = t.cols.back();
    std::string res;
    for (int r = 0; r < int(f.size()); ++r) {
        if (!f[r]) continue;
        std::string term = "(";
        for (int v = 0; v < t.n; ++v) {
            if (v) term += " " + utf8(OP_AND) + " ";
            term += (bitOfRow(r, t.n, v) ? "" : utf8(OP_NOT)) + utf8(VARS[v]);
        }
        term += ")";
        if (!res.empty()) res += " " + utf8(OP_OR) + " ";
        res += term;
    }
    return res.empty() ? "0  (no minterms)" : res;
}

// SKNF: one maxterm for every row where F = 0 (variable with value 1 is negated).
inline std::string sknf(const Table& t) {
    const std::vector<int>& f = t.cols.back();
    std::string res;
    for (int r = 0; r < int(f.size()); ++r) {
        if (f[r]) continue;
        std::string term = "(";
        for (int v = 0; v < t.n; ++v) {
            if (v) term += " " + utf8(OP_OR) + " ";
            term += (bitOfRow(r, t.n, v) ? utf8(OP_NOT) : "") + utf8(VARS[v]);
        }
        term += ")";
        if (!res.empty()) res += " " + utf8(OP_AND) + " ";
        res += term;
    }
    return res.empty() ? "1  (no maxterms)" : res;
}

// numbers of the rows where F == value, e.g. "0, 3, 5, 13, 15"
inline std::string rowsWhere(const Table& t, int value) {
    const std::vector<int>& f = t.cols.back();
    std::string res;
    for (int r = 0; r < int(f.size()); ++r) {
        if (f[r] != value) continue;
        if (!res.empty()) res += ", ";
        res += std::to_string(r);
    }
    return res.empty() ? "-" : res;
}

// ------------------------------------------------------------------ BDD
// Reduction rules (lecture): 1) one terminal 0 and one terminal 1,
// 2) isomorphic sub-diagrams are merged, 3) a node whose two arcs go to the
// same node is removed.  The result depends on the variable order.
struct BddNode {
    int var;  // variable index (0 = x, 1 = y, ...)
    int lo;   // arc for value 0
    int hi;   // arc for value 1
};

struct Bdd {
    std::vector<BddNode> nodes;  // ids 0 and 1 are the terminals
    std::vector<int> order;      // order[level] = variable index
    int root = 0;
    int size() const { return int(nodes.size()) - 2; }  // non-terminal nodes
    int eval(const std::vector<int>& in) const {
        int n = root;
        while (n > 1) n = in[nodes[n].var] ? nodes[n].hi : nodes[n].lo;
        return n;
    }
};

inline Bdd buildBdd(const std::vector<int>& f, int n, const std::vector<int>& order) {
    Bdd b;
    b.order = order;
    b.nodes = {{-1, 0, 0}, {-1, 1, 1}};
    std::map<std::tuple<int, int, int>, int> uniq;
    auto mk = [&](int var, int lo, int hi) {
        if (lo == hi) return lo;  // rule 3
        auto key = std::make_tuple(var, lo, hi);
        auto it = uniq.find(key);
        if (it != uniq.end()) return it->second;  // rule 2
        b.nodes.push_back({var, lo, hi});
        return uniq[key] = int(b.nodes.size()) - 1;
    };
    auto build = [&](auto&& self, int level, int row) -> int {
        if (level == n) return f[row];  // rule 1: terminals 0 / 1
        int v = order[level];
        int lo = self(self, level + 1, row);
        int hi = self(self, level + 1, row | (1 << (n - 1 - v)));
        return mk(v, lo, hi);
    };
    b.root = build(build, 0, 0);
    return b;
}

// all n! variable orders, in lexicographic order (x<y<z<m first)
inline std::vector<std::vector<int>> allOrders(int n) {
    std::vector<int> p(n);
    for (int i = 0; i < n; ++i) p[i] = i;
    std::vector<std::vector<int>> res;
    do {
        res.push_back(p);
    } while (std::next_permutation(p.begin(), p.end()));
    return res;
}

// ------------------------------------------------------------------ Zhegalkin (triangle method)
// f[r] = value on row r (row 0 = all zeros). Coefficient i belongs to the monomial
// made of the variables whose bit is 1 in i (x is the most significant bit).
inline std::vector<int> zhegalkinCoeffs(const std::vector<int>& f) {
    std::vector<int> cur = f, coef;
    while (!cur.empty()) {
        coef.push_back(cur[0]);  // left edge of the triangle
        for (size_t j = 0; j + 1 < cur.size(); ++j) cur[j] ^= cur[j + 1];
        cur.pop_back();
    }
    return coef;
}

// the triangle itself, one level per line (to show the construction steps)
inline std::string zhegalkinTriangle(const std::vector<int>& f) {
    std::vector<int> cur = f;
    std::string s;
    while (!cur.empty()) {
        for (size_t j = 0; j < cur.size(); ++j) {
            s += char('0' + cur[j]);
            s += ' ';
        }
        s += "\n";
        for (size_t j = 0; j + 1 < cur.size(); ++j) cur[j] ^= cur[j + 1];
        cur.pop_back();
    }
    return s;
}

inline std::string zhegalkinString(const std::vector<int>& coef, int n) {
    std::string res;
    for (int i = 0; i < int(coef.size()); ++i) {
        if (!coef[i]) continue;
        std::string mon;
        for (int v = 0; v < n; ++v)
            if (bitOfRow(i, n, v)) mon += utf8(VARS[v]);
        if (mon.empty()) mon = "1";
        if (!res.empty()) res += " " + utf8(OP_XOR) + " ";
        res += mon;
    }
    return res.empty() ? "0" : res;
}

// value of the polynomial for the input values in[v] (0/1)
inline int zhegalkinEval(const std::vector<int>& coef, int n, const std::vector<int>& in) {
    int res = 0;
    for (int i = 0; i < int(coef.size()); ++i) {
        if (!coef[i]) continue;
        int prod = 1;
        for (int v = 0; v < n; ++v)
            if (bitOfRow(i, n, v)) prod &= in[v];
        res ^= prod;
    }
    return res;
}

// ------------------------------------------------------------------ dual function
// F*(x1..xn) = NOT F(NOT x1 .. NOT xn)  ->  dual[r] = 1 xor f[last - r]
inline Table dualTable(const Table& t) {
    const std::vector<int>& f = t.cols.back();
    const int rows = int(f.size());
    std::vector<int> d(rows);
    for (int r = 0; r < rows; ++r) d[r] = 1 ^ f[rows - 1 - r];
    Table res = makeEmptyTable(t.n);
    res.titles.push_back("F*");
    res.cols.push_back(d);
    return res;  // sdnf(res) / vectorString(res) work as usual
}

}  // namespace tt
