// The part of JavaScript the console's settings pages use: functions, variables, the usual statements
// and operators, objects, arrays and strings. No `this`, exceptions or prototypes. Objects live as long
// as the page does.
#pragma once
#include <functional>
#include <memory>

#include "util.h"

namespace mnw {
namespace js {

struct Obj;
struct Node;

struct Value {
    enum Type : u8 { kUndefined, kNull, kBool, kNumber, kString, kObject };
    Type type = kUndefined;
    double num = 0;                                   // also a boolean's
    std::shared_ptr<const std::string> str;
    Obj* obj = nullptr;

    Value() = default;
    Value(double n) : type(kNumber), num(n) {}
    Value(int n) : type(kNumber), num(n) {}
    Value(bool b) : type(kBool), num(b) {}
    Value(const std::string& s) : type(kString), str(std::make_shared<const std::string>(s)) {}
    Value(const char* s) : Value(std::string(s)) {}
    Value(Obj* o) : type(o ? kObject : kNull), obj(o) {}

    bool truthy() const;
    double number() const;
    std::string string() const;
};

using Args = std::vector<Value>;
using Native = std::function<Value(Args&)>;

// Anything with properties. The page's elements and the console's objects derive from it.
struct Obj {
    std::map<std::string, Value> props;
    std::vector<Value> items;                         // an array's
    bool array = false;
    const Node* fn = nullptr;                         // a function of the script's...
    Obj* scope = nullptr;                             // ... and where it was made
    Native native;                                    // or one of the menu's
    virtual ~Obj() {}
    virtual Value get(const std::string& name);
    virtual void set(const std::string& name, const Value& v);
    bool callable() const { return fn || native; }
};

class Interpreter {
public:
    Interpreter();
    ~Interpreter();                                   // where Node is complete
    Obj* globals() const { return globals_; }
    std::function<bool(const std::string&, Value&)> lookup;  // for names the program never declared
    template <class T = Obj> T* make() { T* o = new T(); heap_.emplace_back(o); return o; }
    Obj* function(Native f) { Obj* o = make(); o->native = std::move(f); return o; }
    Obj* array(const Args& items = Args()) { Obj* o = make(); o->array = true; o->items = items; return o; }
    void run(const std::string& source);             // throws Error
    Value call(Obj* f, Args args = Args());          // throws Error
    void adopt(Obj* o) { heap_.emplace_back(o); }     // an object made elsewhere, to live as long as these

private:
    struct Flow;
    Value eval(const Node* n, Obj* scope);
    void exec(const Node* n, Obj* scope, Flow& flow);
    void hoist(const Node* n, Obj* scope);
    Value member(const Value& base, const std::string& name);
    void set_member(const Value& base, const std::string& name, const Value& v);
    Value* variable(const std::string& name, Obj* scope);
    void tick();

    std::vector<std::unique_ptr<Obj>> heap_;
    std::vector<std::unique_ptr<Node>> nodes_;        // the programs: functions keep pointing into them
    Obj* globals_;
    int depth_ = 0;
    long steps_ = 0;
};

}  // namespace js
}  // namespace mnw
