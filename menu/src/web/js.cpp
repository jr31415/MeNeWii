#include "js.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace mnw {
namespace js {

struct Node {
    enum Kind : u8 {
        kBlock, kVar, kFunction, kIf, kFor, kWhile, kSwitch, kCase, kBreak, kContinue, kReturn, kExpr, kEmpty,
        kNumber, kString, kName, kTrue, kFalse, kNull, kUndefinedLit, kMember, kIndex, kCall, kNew, kUnary, kPrefix, kPostfix,
        kBinary, kLogical, kAssign, kCond, kComma
    } kind;
    std::string s;                                    // a name, a string or an operator
    double num = 0;
    std::vector<Node*> kids;
    std::vector<std::string> params;                  // of a function
};

// --- values ---------------------------------------------------------------------------------
namespace {
// By the bits: the Wii's build lets the compiler suppose there is no NaN, and scripts do meet it.
bool finite(double v) { u64 u; std::memcpy(&u, &v, 8); return (u >> 52 & 0x7FF) != 0x7FF; }
bool nan(double v) { u64 u; std::memcpy(&u, &v, 8); return !finite(v) && (u << 12) != 0; }
}  // namespace

bool Value::truthy() const {
    switch (type) {
        case kUndefined: case kNull: return false;
        case kBool: case kNumber: return num != 0 && !nan(num);
        case kString: return !str->empty();
        default: return true;
    }
}

double Value::number() const {
    switch (type) {
        case kBool: case kNumber: return num;
        case kNull: return 0;
        case kString: {
            const char* p = str->c_str();
            while (*p == ' ' || *p == '\t' || *p == '\n') p++;
            if (!*p) return 0;
            char* end = nullptr;
            const double v = std::strtod(p, &end);
            while (*end == ' ' || *end == '\t' || *end == '\n') end++;
            return *end ? NAN : v;
        }
        case kObject: return obj->array && obj->items.size() == 1 ? obj->items[0].number() : NAN;
        default: return NAN;
    }
}

std::string Value::string() const {
    switch (type) {
        case kUndefined: return "undefined";
        case kNull: return "null";
        case kBool: return num ? "true" : "false";
        case kNumber:
            if (nan(num)) return "NaN";
            if (num == std::floor(num) && std::fabs(num) < 1e15) return fmt("%.0f", num);
            return fmt("%g", num);
        case kString: return *str;
        default:
            if (obj->array) {
                std::string s;
                for (size_t i = 0; i < obj->items.size(); i++) s += (i ? "," : "") + obj->items[i].string();
                return s;
            }
            return obj->callable() ? "function" : "[object]";
    }
}

Value Obj::get(const std::string& name) {
    if (array && name == "length") return (double)items.size();
    auto f = props.find(name);
    return f == props.end() ? Value() : f->second;
}
void Obj::set(const std::string& name, const Value& v) { props[name] = v; }

// --- reading the program --------------------------------------------------------------------
namespace {

struct Token { enum Kind { kEnd, kName, kNumber, kString, kPunct } kind = kEnd; std::string s; double num = 0; bool line = false; };

std::vector<Token> split(const std::string& src) {
    std::vector<Token> out;
    size_t i = 0;
    bool line = true;
    const size_t n = src.size();
    auto starts = [&](const char* t) { return src.compare(i, std::strlen(t), t) == 0; };
    while (i < n) {
        const unsigned char c = src[i];
        if (c == '\n' || c == '\r') { line = true; i++; continue; }
        if (c <= ' ') { i++; continue; }
        // Comments, including the ones that hid scripts from old browsers.
        if (starts("//") || starts("<!--") || (line && starts("-->"))) { while (i < n && src[i] != '\n' && src[i] != '\r') i++; continue; }
        if (starts("/*")) { const size_t e = src.find("*/", i + 2); i = e == std::string::npos ? n : e + 2; continue; }
        Token t;
        t.line = line;
        line = false;
        if (std::isalpha(c) || c == '_' || c == '$' || c >= 0x80) {
            size_t b = i;
            while (i < n && (std::isalnum((unsigned char)src[i]) || src[i] == '_' || src[i] == '$' || (unsigned char)src[i] >= 0x80)) i++;
            t.kind = Token::kName;
            t.s = src.substr(b, i - b);
        } else if (std::isdigit(c) || (c == '.' && i + 1 < n && std::isdigit((unsigned char)src[i + 1]))) {
            char* end = nullptr;
            t.num = starts("0x") || starts("0X") ? (double)std::strtoul(src.c_str() + i, &end, 16) : std::strtod(src.c_str() + i, &end);
            i = (size_t)(end - src.c_str());
            t.kind = Token::kNumber;
        } else if (c == '"' || c == '\'') {
            i++;
            t.kind = Token::kString;
            while (i < n && (unsigned char)src[i] != c && src[i] != '\n') {
                char ch = src[i++];
                if (ch == '\\' && i < n) {
                    ch = src[i++];
                    if (ch == 'n') ch = '\n';
                    else if (ch == 't') ch = '\t';
                    else if (ch == 'r') ch = '\r';
                    else if (ch == 'u' && i + 4 <= n) { put_utf8(t.s, (u32)std::strtoul(src.substr(i, 4).c_str(), nullptr, 16)); i += 4; continue; }
                }
                t.s += ch;
            }
            i++;
        } else {
            static const char* const kPunct[] = {">>>=", "===", "!==", ">>>", "<<=", ">>=", "&&", "||", "==", "!=", "<=", ">=", "++", "--", "+=", "-=", "*=", "/=", "%=",
                                                 "&=", "|=", "^=", "<<", ">>", "{", "}", "(", ")", "[", "]", ";", ",", "<", ">", "+", "-", "*", "/", "%", "&",
                                                 "|", "^", "!", "~", "?", ":", "=", "."};
            t.kind = Token::kPunct;
            for (const char* p : kPunct) if (starts(p)) { t.s = p; break; }
            if (t.s.empty()) throw Error(fmt("script: unexpected character 0x%02x", c));
            i += t.s.size();
        }
        out.push_back(std::move(t));
    }
    out.push_back(Token{Token::kEnd, "", 0, true});
    return out;
}

class Parser {
public:
    Parser(const std::string& src, std::vector<std::unique_ptr<Node>>& nodes) : t_(split(src)), nodes_(nodes) {}
    Node* program() {
        Node* b = make(Node::kBlock);
        while (peek().kind != Token::kEnd) b->kids.push_back(statement());
        return b;
    }

private:
    Node* make(Node::Kind k, const std::string& s = "") { nodes_.emplace_back(new Node{k, s, 0, {}, {}}); return nodes_.back().get(); }
    const Token& peek(int ahead = 0) const { return t_[std::min(at_ + (size_t)ahead, t_.size() - 1)]; }
    bool is(const char* p) const { return peek().kind == Token::kPunct && peek().s == p; }
    bool word(const char* w) const { return peek().kind == Token::kName && peek().s == w; }
    bool take(const char* p) { if (!is(p)) return false; at_++; return true; }
    bool take_word(const char* w) { if (!word(w)) return false; at_++; return true; }
    void expect(const char* p) { if (!take(p)) throw Error(std::string("script: expected ") + p + " before " + peek().s); }
    std::string name() { if (peek().kind != Token::kName) throw Error("script: expected a name before " + peek().s); return t_[at_++].s; }

    Node* statement() {
        if (++depth_ > 200) throw Error("script: too deeply nested");
        Node* n = statement_inner();
        depth_--;
        return n;
    }
    Node* statement_inner() {
        if (take("{")) {
            Node* b = make(Node::kBlock);
            while (!take("}")) { if (peek().kind == Token::kEnd) throw Error("script: unclosed block"); b->kids.push_back(statement()); }
            return b;
        }
        if (take(";")) return make(Node::kEmpty);
        if (take_word("var")) { Node* v = declarations(); take(";"); return v; }
        if (take_word("function")) return function(name());
        if (take_word("if")) {
            Node* n = make(Node::kIf);
            expect("("); n->kids.push_back(expression()); expect(")");
            n->kids.push_back(statement());
            if (take_word("else")) n->kids.push_back(statement());
            return n;
        }
        if (take_word("while")) {
            Node* n = make(Node::kWhile);
            expect("("); n->kids.push_back(expression()); expect(")");
            n->kids.push_back(statement());
            return n;
        }
        if (take_word("for")) {
            Node* n = make(Node::kFor);
            expect("(");
            n->kids.push_back(is(";") ? make(Node::kEmpty) : take_word("var") ? declarations() : wrap(expression())); expect(";");
            n->kids.push_back(is(";") ? make(Node::kTrue) : expression()); expect(";");
            n->kids.push_back(is(")") ? make(Node::kEmpty) : wrap(expression())); expect(")");
            n->kids.push_back(statement());
            return n;
        }
        if (take_word("switch")) {
            Node* n = make(Node::kSwitch);
            expect("("); n->kids.push_back(expression()); expect(")");
            expect("{");
            while (!take("}")) {
                Node* c = make(Node::kCase);
                if (take_word("default")) c->s = "default";
                else { if (!take_word("case")) throw Error("script: expected case before " + peek().s); c->kids.push_back(expression()); }
                expect(":");
                Node* body = make(Node::kBlock);
                while (!is("}") && !word("case") && !word("default")) { if (peek().kind == Token::kEnd) throw Error("script: unclosed switch"); body->kids.push_back(statement()); }
                c->kids.push_back(body);
                n->kids.push_back(c);
            }
            return n;
        }
        if (take_word("break")) { take(";"); return make(Node::kBreak); }
        if (take_word("continue")) { take(";"); return make(Node::kContinue); }
        if (take_word("return")) {
            Node* n = make(Node::kReturn);
            if (!is(";") && !is("}") && !peek().line) n->kids.push_back(expression());
            take(";");
            return n;
        }
        Node* e = wrap(expression());
        take(";");
        return e;
    }
    Node* wrap(Node* e) { Node* n = make(Node::kExpr); n->kids.push_back(e); return n; }
    Node* declarations() {
        Node* v = make(Node::kVar);
        do {
            Node* one = make(Node::kName, name());
            if (take("=")) one->kids.push_back(assignment());
            v->kids.push_back(one);
        } while (take(","));
        return v;
    }
    Node* function(const std::string& n) {
        Node* f = make(Node::kFunction, n);
        expect("(");
        while (!take(")")) { f->params.push_back(name()); take(","); }
        if (!is("{")) throw Error("script: a function needs a body");
        f->kids.push_back(statement());
        return f;
    }

    Node* expression() {
        Node* a = assignment();
        while (take(",")) { Node* n = make(Node::kComma); n->kids = {a, assignment()}; a = n; }
        return a;
    }
    Node* assignment() {
        Node* a = conditional();
        static const char* const kOps[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", ">>>="};
        for (const char* op : kOps)
            if (is(op)) {
                if (a->kind != Node::kName && a->kind != Node::kMember && a->kind != Node::kIndex) throw Error("script: cannot assign to that");
                at_++;
                Node* n = make(Node::kAssign, op);
                n->kids = {a, assignment()};
                return n;
            }
        return a;
    }
    Node* conditional() {
        Node* a = binary(0);
        if (!take("?")) return a;
        Node* n = make(Node::kCond);
        Node* yes = assignment();
        expect(":");
        n->kids = {a, yes, assignment()};
        return n;
    }
    static int level(const std::string& op) {
        static const std::pair<const char*, int> kLevels[] = {{"||", 1}, {"&&", 2}, {"|", 3}, {"^", 4}, {"&", 5}, {"==", 6}, {"!=", 6}, {"===", 6}, {"!==", 6},
                                                              {"<", 7}, {">", 7}, {"<=", 7}, {">=", 7}, {"<<", 8}, {">>", 8}, {">>>", 8}, {"+", 9}, {"-", 9},
                                                              {"*", 10}, {"/", 10}, {"%", 10}};
        for (const auto& l : kLevels) if (op == l.first) return l.second;
        return 0;
    }
    Node* binary(int above) {
        Node* a = unary();
        while (peek().kind == Token::kPunct) {
            const int l = level(peek().s);
            if (l <= above) break;
            const std::string op = t_[at_++].s;
            Node* n = make(l <= 2 ? Node::kLogical : Node::kBinary, op);
            n->kids = {a, binary(l)};
            a = n;
        }
        return a;
    }
    Node* unary() {
        for (const char* op : {"!", "-", "+", "~", "++", "--"})
            if (is(op)) {
                at_++;
                Node* n = make(op[0] == op[1] ? Node::kPrefix : Node::kUnary, op);
                n->kids = {unary()};
                return n;
            }
        if (word("void") || word("typeof")) { Node* n = make(Node::kUnary, t_[at_++].s); n->kids = {unary()}; return n; }
        Node* a = postfix();
        if ((is("++") || is("--")) && !peek().line) { Node* n = make(Node::kPostfix, t_[at_++].s); n->kids = {a}; return n; }
        return a;
    }
    Node* postfix() {
        Node* a;
        if (take_word("new")) {
            a = make(Node::kNew);
            Node* what = make(Node::kName, name());
            while (take(".")) { Node* m = make(Node::kMember, name()); m->kids = {what}; what = m; }
            a->kids = {what};
            if (take("(")) while (!take(")")) { a->kids.push_back(assignment()); take(","); }
        } else a = primary();
        for (;;) {
            if (take(".")) { Node* m = make(Node::kMember, name()); m->kids = {a}; a = m; }
            else if (take("[")) { Node* m = make(Node::kIndex); m->kids = {a, expression()}; expect("]"); a = m; }
            else if (take("(")) {
                Node* c = make(Node::kCall);
                c->kids = {a};
                while (!take(")")) { c->kids.push_back(assignment()); take(","); }
                a = c;
            } else return a;
        }
    }
    Node* primary() {
        const Token t = peek();
        if (t.kind == Token::kNumber) { at_++; Node* n = make(Node::kNumber); n->num = t.num; return n; }
        if (t.kind == Token::kString) { at_++; return make(Node::kString, t.s); }
        if (t.kind == Token::kName) {
            at_++;
            if (t.s == "true") return make(Node::kTrue);
            if (t.s == "false") return make(Node::kFalse);
            if (t.s == "null") return make(Node::kNull);
            if (t.s == "undefined") return make(Node::kUndefinedLit);
            if (t.s == "function") return function(peek().kind == Token::kName ? name() : "");
            return make(Node::kName, t.s);
        }
        if (take("(")) { Node* e = expression(); expect(")"); return e; }
        if (take("[")) {                              // an array written out
            Node* n = make(Node::kNew);
            n->kids = {make(Node::kName, "Array")};
            n->s = "[]";
            while (!take("]")) { n->kids.push_back(assignment()); take(","); }
            return n;
        }
        throw Error("script: unexpected " + (t.kind == Token::kEnd ? std::string("end") : t.s));
    }

    std::vector<Token> t_;
    std::vector<std::unique_ptr<Node>>& nodes_;
    size_t at_ = 0;
    int depth_ = 0;
};

int32_t to_int(double d) {
    if (!finite(d)) return 0;
    return (int32_t)(uint32_t)(int64_t)std::fmod(std::trunc(d), 4294967296.0);
}

}  // namespace

// --- running it -----------------------------------------------------------------------------
struct Interpreter::Flow {
    enum Kind { kNormal, kBreak, kContinue, kReturn } kind = kNormal;
    Value value;
};

Interpreter::Interpreter() { globals_ = make(); }
Interpreter::~Interpreter() {}

void Interpreter::tick() { if (++steps_ > 4000000) throw Error("script: runs too long"); }

void Interpreter::run(const std::string& src) {
    Parser p(src, nodes_);
    const Node* program = p.program();
    steps_ = 0;
    hoist(program, globals_);
    Flow flow;
    exec(program, globals_, flow);
}

Value Interpreter::call(Obj* f, Args args) {
    if (!f || !f->callable()) return Value();
    if (f->native) return f->native(args);
    if (depth_ > 60) throw Error("script: calls too deep");
    Obj* scope = make();
    scope->scope = f->scope;
    const Node* n = f->fn;
    for (size_t i = 0; i < n->params.size(); i++) scope->props[n->params[i]] = i < args.size() ? args[i] : Value();
    scope->props["arguments"] = f->props["arguments"] = array(args);   // old pages also ask the function for them
    hoist(n->kids[0], scope);
    Flow flow;
    depth_++;
    try { exec(n->kids[0], scope, flow); }
    catch (...) { depth_--; throw; }
    depth_--;
    return flow.kind == Flow::kReturn ? flow.value : Value();
}

// Functions can be called before the line that declares them; variables exist from the start of theirs.
void Interpreter::hoist(const Node* n, Obj* scope) {
    switch (n->kind) {
        case Node::kFunction: {
            Obj* f = make();
            f->fn = n;
            f->scope = scope;
            scope->props[n->s] = f;
            return;
        }
        case Node::kVar:
            for (const Node* v : n->kids) if (!scope->props.count(v->s)) scope->props[v->s] = Value();
            return;
        case Node::kBlock: case Node::kIf: case Node::kFor: case Node::kWhile: case Node::kSwitch: case Node::kCase:
            for (const Node* k : n->kids) hoist(k, scope);
            return;
        default: return;
    }
}

Value* Interpreter::variable(const std::string& name, Obj* scope) {
    for (Obj* s = scope; s; s = s == globals_ ? nullptr : s->scope ? s->scope : globals_) {
        auto f = s->props.find(name);
        if (f != s->props.end()) return &f->second;
    }
    return nullptr;
}

void Interpreter::exec(const Node* n, Obj* scope, Flow& flow) {
    tick();
    switch (n->kind) {
        case Node::kBlock:
            for (const Node* k : n->kids) { exec(k, scope, flow); if (flow.kind != Flow::kNormal) return; }
            return;
        case Node::kVar:
            for (const Node* v : n->kids) if (!v->kids.empty()) { const Value x = eval(v->kids[0], scope); if (Value* p = variable(v->s, scope)) *p = x; else scope->props[v->s] = x; }
            return;
        case Node::kIf:
            if (eval(n->kids[0], scope).truthy()) exec(n->kids[1], scope, flow);
            else if (n->kids.size() > 2) exec(n->kids[2], scope, flow);
            return;
        case Node::kWhile:
            while (eval(n->kids[0], scope).truthy()) {
                tick();
                exec(n->kids[1], scope, flow);
                if (flow.kind == Flow::kReturn) return;
                const bool stop = flow.kind == Flow::kBreak;
                flow.kind = Flow::kNormal;
                if (stop) return;
            }
            return;
        case Node::kFor:
            exec(n->kids[0], scope, flow);
            while (eval(n->kids[1], scope).truthy()) {
                tick();
                exec(n->kids[3], scope, flow);
                if (flow.kind == Flow::kReturn) return;
                const bool stop = flow.kind == Flow::kBreak;
                flow.kind = Flow::kNormal;
                if (stop) return;
                exec(n->kids[2], scope, flow);
            }
            return;
        case Node::kSwitch: {
            const Value v = eval(n->kids[0], scope);
            size_t from = 0;
            for (size_t i = 1; i < n->kids.size() && !from; i++) {
                const Node* c = n->kids[i];
                if (c->s == "default") continue;
                const Value w = eval(c->kids[0], scope);
                const bool same = v.type == Value::kString && w.type == Value::kString ? *v.str == *w.str : v.number() == w.number();
                if (same) from = i;
            }
            for (size_t i = 1; i < n->kids.size() && !from; i++) if (n->kids[i]->s == "default") from = i;
            for (size_t i = from; from && i < n->kids.size(); i++) {
                exec(n->kids[i]->kids.back(), scope, flow);
                if (flow.kind == Flow::kBreak) { flow.kind = Flow::kNormal; return; }
                if (flow.kind != Flow::kNormal) return;
            }
            return;
        }
        case Node::kBreak: flow.kind = Flow::kBreak; return;
        case Node::kContinue: flow.kind = Flow::kContinue; return;
        case Node::kReturn:
            flow.value = n->kids.empty() ? Value() : eval(n->kids[0], scope);
            flow.kind = Flow::kReturn;
            return;
        case Node::kExpr: eval(n->kids[0], scope); return;
        default: return;                              // functions are already there
    }
}

Value Interpreter::member(const Value& base, const std::string& name) {
    if (base.type == Value::kObject) return base.obj->get(name);
    if (base.type == Value::kString) {
        const std::shared_ptr<const std::string> s = base.str;
        if (name == "length") return (double)s->size();
        if (name == "indexOf") return function([s](Args& a) {
            const size_t from = a.size() > 1 ? (size_t)std::max(0.0, a[1].number()) : 0;
            const size_t at = a.empty() ? std::string::npos : s->find(a[0].string(), from);
            return Value(at == std::string::npos ? -1 : (int)at);
        });
        if (name == "substring" || name == "substr") return function([s, name](Args& a) {
            const int len = (int)s->size();
            auto clamp = [&](double v) { return nan(v) ? 0 : (int)std::min((double)len, std::max(0.0, v)); };
            int b = a.empty() ? 0 : clamp(a[0].number()), e = a.size() > 1 ? clamp(a[1].number()) : len;
            if (name == "substr") e = a.size() > 1 ? clamp(b + a[1].number()) : len;
            if (b > e) std::swap(b, e);
            return Value(s->substr(b, e - b));
        });
        if (name == "charAt") return function([s](Args& a) { const size_t i = a.empty() ? 0 : (size_t)std::max(0.0, a[0].number()); return Value(i < s->size() ? s->substr(i, 1) : std::string()); });
        if (name == "toString") return function([s](Args&) { return Value(*s); });
        if (name == "fontcolor") return function([s](Args& a) { return Value("<font color=\"" + (a.empty() ? std::string() : a[0].string()) + "\">" + *s + "</font>"); });
        return Value();
    }
    if (base.type == Value::kNumber && name == "toString") { const std::string s = base.string(); return function([s](Args&) { return Value(s); }); }
    if (base.type == Value::kUndefined || base.type == Value::kNull) throw Error("script: nothing has no " + name);
    return Value();
}

void Interpreter::set_member(const Value& base, const std::string& name, const Value& v) {
    if (base.type == Value::kObject) {
        Obj* o = base.obj;
        if (o->array) {
            char* end = nullptr;
            const long i = std::strtol(name.c_str(), &end, 10);
            if (!name.empty() && !*end && i >= 0 && i < 10000) {
                if ((size_t)i >= o->items.size()) o->items.resize(i + 1);
                o->items[i] = v;
                return;
            }
        }
        o->set(name, v);
    } else if (base.type == Value::kUndefined || base.type == Value::kNull) throw Error("script: nothing cannot have a " + name);
}

Value Interpreter::eval(const Node* n, Obj* scope) {
    tick();
    switch (n->kind) {
        case Node::kNumber: return n->num;
        case Node::kString: return n->s;
        case Node::kTrue: return Value(true);
        case Node::kFalse: return Value(false);
        case Node::kNull: return Value((Obj*)nullptr);
        case Node::kUndefinedLit: return Value();
        case Node::kName: {
            if (Value* v = variable(n->s, scope)) return *v;
            const Value v = globals_->get(n->s);      // the page may answer for names it has
            if (v.type == Value::kUndefined) throw Error("script: no such thing as " + n->s);
            return v;
        }
        case Node::kFunction: { Obj* f = make(); f->fn = n; f->scope = scope; return f; }
        case Node::kComma: eval(n->kids[0], scope); return eval(n->kids[1], scope);
        case Node::kCond: return eval(n->kids[eval(n->kids[0], scope).truthy() ? 1 : 2], scope);
        case Node::kLogical: {
            const Value a = eval(n->kids[0], scope);
            return a.truthy() == (n->s == "||") ? a : eval(n->kids[1], scope);
        }
        case Node::kMember: return member(eval(n->kids[0], scope), n->s);
        case Node::kIndex: {
            const Value base = eval(n->kids[0], scope), key = eval(n->kids[1], scope);
            if (base.type == Value::kObject && base.obj->array && key.type == Value::kNumber) {
                const size_t i = (size_t)key.num;
                return key.num >= 0 && i < base.obj->items.size() ? base.obj->items[i] : Value();
            }
            return member(base, key.string());
        }
        case Node::kCall: {
            const Node* what = n->kids[0];
            Value f = eval(what, scope);
            Args args;
            for (size_t i = 1; i < n->kids.size(); i++) args.push_back(eval(n->kids[i], scope));
            if (f.type != Value::kObject || !f.obj->callable()) throw Error("script: " + (what->s.empty() ? std::string("that") : what->s) + " is not a function");
            return call(f.obj, std::move(args));
        }
        case Node::kNew: {
            const Value f = eval(n->kids[0], scope);
            Args args;
            for (size_t i = 1; i < n->kids.size(); i++) args.push_back(eval(n->kids[i], scope));
            if (n->s == "[]") return array(args);
            if (f.type != Value::kObject || !f.obj->native) throw Error("script: cannot make a " + n->kids[0]->s);
            return f.obj->native(args);
        }
        case Node::kUnary: {
            if (n->s == "typeof") {
                const Node* k = n->kids[0];
                const Value v = k->kind == Node::kName && !variable(k->s, scope) ? globals_->get(k->s) : eval(k, scope);
                static const char* const kTypes[] = {"undefined", "object", "boolean", "number", "string", "object"};
                return v.type == Value::kObject && v.obj->callable() ? "function" : kTypes[v.type];
            }
            const Value v = eval(n->kids[0], scope);
            if (n->s == "!") return Value(!v.truthy());
            if (n->s == "-") return -v.number();
            if (n->s == "+") return v.number();
            if (n->s == "~") return ~to_int(v.number());
            return Value();                           // void
        }
        case Node::kAssign: case Node::kPrefix: case Node::kPostfix: {
            // The place: a variable, or an object's property.
            const Node* t = n->kids[0];
            Value base;
            std::string key;
            Value* var = nullptr;
            if (t->kind == Node::kName) {
                var = variable(t->s, scope);
                if (!var) { globals_->props[t->s] = Value(); var = &globals_->props[t->s]; }
            } else {
                base = eval(t->kids[0], scope);
                key = t->kind == Node::kMember ? t->s : eval(t->kids[1], scope).string();
            }
            auto read = [&] { return var ? *var : base.type == Value::kObject && base.obj->array && !key.empty() && std::isdigit((unsigned char)key[0])
                                                      ? (std::strtoul(key.c_str(), nullptr, 10) < base.obj->items.size() ? base.obj->items[std::strtoul(key.c_str(), nullptr, 10)] : Value())
                                                      : member(base, key); };
            auto write = [&](const Value& v) { if (var) *var = v; else set_member(base, key, v); };
            if (n->kind != Node::kAssign) {
                const double was = read().number(), now = was + (n->s == "++" ? 1 : -1);
                write(now);
                return n->kind == Node::kPrefix ? now : was;
            }
            Value v;
            if (n->s == "=") v = eval(n->kids[1], scope);
            else {
                const Value a = read(), b = eval(n->kids[1], scope);
                const std::string op = n->s.substr(0, n->s.size() - 1);
                if (op == "+" && (a.type == Value::kString || b.type == Value::kString)) v = a.string() + b.string();
                else {
                    const double x = a.number(), y = b.number();
                    v = op == "+" ? x + y : op == "-" ? x - y : op == "*" ? x * y : op == "/" ? x / y : op == "%" ? std::fmod(x, y)
                        : op == "&" ? (double)(to_int(x) & to_int(y)) : op == "|" ? (double)(to_int(x) | to_int(y)) : op == "^" ? (double)(to_int(x) ^ to_int(y))
                        : op == "<<" ? (double)(int32_t)((uint32_t)to_int(x) << (to_int(y) & 31)) : (double)(to_int(x) >> (to_int(y) & 31));
                }
            }
            write(v);
            return v;
        }
        case Node::kBinary: {
            const Value a = eval(n->kids[0], scope), b = eval(n->kids[1], scope);
            const std::string& op = n->s;
            auto same = [&](bool strict) {
                if (a.type == b.type) {
                    switch (a.type) {
                        case Value::kString: return *a.str == *b.str;
                        case Value::kObject: return a.obj == b.obj;
                        case Value::kUndefined: case Value::kNull: return true;
                        default: return a.num == b.num;
                    }
                }
                if (strict) return false;
                const bool na = a.type == Value::kUndefined || a.type == Value::kNull, nb = b.type == Value::kUndefined || b.type == Value::kNull;
                if (na || nb) return na && nb;
                return a.number() == b.number();
            };
            if (op == "==") return Value(same(false));
            if (op == "!=") return Value(!same(false));
            if (op == "===") return Value(same(true));
            if (op == "!==") return Value(!same(true));
            if (op == "+") {
                if (a.type == Value::kString || b.type == Value::kString || a.type == Value::kObject || b.type == Value::kObject) return a.string() + b.string();
                return a.number() + b.number();
            }
            if (op[0] == '<' || op[0] == '>') {
                if (op == "<<") return (double)(int32_t)((uint32_t)to_int(a.number()) << (to_int(b.number()) & 31));
                if (op == ">>") return (double)(to_int(a.number()) >> (to_int(b.number()) & 31));
                if (op == ">>>") return (double)((uint32_t)to_int(a.number()) >> (to_int(b.number()) & 31));
                int c;
                if (a.type == Value::kString && b.type == Value::kString) c = a.str->compare(*b.str) < 0 ? -1 : *a.str == *b.str ? 0 : 1;
                else {
                    const double x = a.number(), y = b.number();
                    if (nan(x) || nan(y)) return Value(false);
                    c = x < y ? -1 : x == y ? 0 : 1;
                }
                return Value(op == "<" ? c < 0 : op == ">" ? c > 0 : op == "<=" ? c <= 0 : c >= 0);
            }
            const double x = a.number(), y = b.number();
            if (op == "-") return x - y;
            if (op == "*") return x * y;
            if (op == "/") return x / y;
            if (op == "%") return std::fmod(x, y);
            if (op == "&") return (double)(to_int(x) & to_int(y));
            if (op == "|") return (double)(to_int(x) | to_int(y));
            return (double)(to_int(x) ^ to_int(y));
        }
        default: return Value();
    }
}

}  // namespace js
}  // namespace mnw
