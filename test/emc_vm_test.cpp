#include <eastwood/EmcVm.h>
#include <eastwood/EmcFileAssemble.h>
#include <eastwood/EmcFileDisassemble.h>
#include <eastwood/Exception.h>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
void check(bool condition,const char* context)
{
    if (!condition) throw std::runtime_error(context);
}
std::vector<uint8_t> compile(const std::string& text)
{
    std::istringstream source(text);
    std::ostringstream output(std::ios::binary);
    eastwood::EmcFileAssemble assembler(source,output);
    if (!assembler.execute())
        throw std::runtime_error("Could not assemble fixture");
    const auto data=output.str();
    return {data.begin(),data.end()};
}
template<class F> void reject(F&& block,const char* why)
{
    try { block(); } catch(const std::exception&) { return; }
    throw std::runtime_error(why);
}

void checkFunctionTable(const std::string& prefix, unsigned count, unsigned firstNull)
{
    // Start with the historical spelling, then exercise every encoded slot.
    auto binary = compile(prefix + "execute Null\n");
    check(binary.back() == firstNull, "Changed symbolic Null encoding");
    for (unsigned id = 0; id < count; ++id) {
        binary.back() = static_cast<uint8_t>(id);
        std::istringstream input(std::string(binary.begin(), binary.end()));
        std::ostringstream listing;
        eastwood::EmcFileDisassemble disassembler(input, listing);
        check(disassembler.execute() && compile(listing.str()) == binary,
              "Listing changed the execute slot");
        eastwood::EmcVmSession session{eastwood::EmcVm(binary)};
        check(session.type() == disassembler.type() && session.function() == id,
              "Execute dispatched to the wrong table or slot");
        session.resume(0xbeef);
        check(!session.function() && session.state().returnValue == 0xbeef,
              "Lost host result at end of code");
    }
    binary.back() = static_cast<uint8_t>(count);
    reject([&] { (void)eastwood::EmcVmSession(eastwood::EmcVm(binary)); },
           "Out-of-table slot accepted by a session");
    for (const auto& token : {std::to_string(count), std::string("65536"),
                              std::string("-1"), std::string("1x")}) {
        try {
            (void)compile(prefix + "execute " + token + "\n");
            throw std::runtime_error("Bad execute slot accepted");
        } catch (const eastwood::FileException&) {}
    }
}

void checkSessions()
{
    using namespace eastwood;
    // Synthetic queries with the same slot numbers and stack convention as
    // OpenDUNE. In Unit, slot zero looks up a detail. In Build/Team it delays.
    const EmcVm unit(compile(
        "[Unit]\n[Carryall]\npush 99\npopret (Return)\n[Ornithopter]\n"
        "push 3\nexecute GetDetail\nspadd 1\npushOp 0\npopreg 1\n"
        "push 27\nexecute Delay\nspadd 1\npushOp 0\npopret (Return)\n"));
    EmcVmSession query(unit, 1, 10);
    check(query.type() == script_UNIT && query.function() == 0 &&
          query.argument(1) == 3 && query.state().executed == 2, "Unit detail");
    EmcVmSession moved(std::move(query));
    reject([&] { query.resume(0); }, "Resumed a moved-from session");
    moved.resume(42);
    check(moved.function() == 16 && moved.state().registers[1] == 42 &&
          moved.argument(1) == 27, "Unit delay and saved index");
    moved.resume(moved.argument(1) / 5);
    check(!moved.function() && moved.state().stack.empty() &&
          moved.state().returnValue == 5 && moved.state().executed == 10,
          "Unit caller cleanup or delay result");
    reject([&] { moved.resume(0); }, "Resumed a completed session");
    reject([&] { (void)moved.argument(1); }, "Read a stale argument");
    check(unit.run().returnValue == 99, "Session changed the original program");

    EmcVmSession build{EmcVm(compile(
        "[Build]\n[Concrete]\nexecute GetFrame\npushOp 0\npush 24\n"
        "execute Delay\nspadd 1\npushOp 0\nevaluate Add\npopret (Return)\n"))};
    EmcVmSession team{EmcVm(compile(
        "[Team]\n[Normal]\nexecute UnitsUsingThisTeam\npushOp 0\n"
        "execute Delay\nspadd 1\npushOp 0\npopret (Return)\n"))};
    check(build.type() == script_BUILD && build.function() == 13 &&
          team.type() == script_TEAM && team.function() == 2, "State queries");
    build.resume(2);
    team.resume(11);
    check(build.function() == 0 && build.argument(1) == 24 && build.argument(2) == 2 &&
          team.function() == 0 && team.argument(1) == 11, "Interleaved arguments");
    team.resume(team.argument(1) / 5);
    build.resume(build.argument(1) / 5);
    check(team.state().returnValue == 2 && build.state().returnValue == 6 &&
          team.state().stack.empty() && build.state().stack.empty(), "Host results");

    EmcVmSession nested{EmcVm(compile(
        "[Unit]\n[Carryall]\npush 88\npushOp 1\ngoto inner\nspadd 1\n"
        "pushOp 0\npopret (Return)\ninner:\npushWord 65535\npush 7\n"
        "execute RandomNumber\nspadd 2\npopret (Return)\n"))};
    check(nested.function() == 23 && nested.argument(1) == 7 &&
          nested.argument(2) == 65535, "Top-first argument order");
    reject([&] { (void)nested.argument(0); }, "Zero argument index");
    reject([&] { (void)nested.argument(3); }, "Peek crossed call frame");
    moved = std::move(nested);
    moved.resume(1234);
    check(!moved.function() && moved.state().returnValue == 1234 &&
          moved.state().stack.empty(), "Resumed nested call");

    EmcVmSession loop(EmcVm(compile("[Team]\n[Normal]\nagain:\nexecute Null\ngoto again\n")), 0, 3);
    loop.resume(0);
    check(loop.function() == 14 && loop.state().executed == 3, "Lost budget across resume");
    reject([&] { loop.resume(0); }, "Pause reset the instruction budget");
    reject([&] { loop.resume(0); }, "Resumed after a failed run");
    // A host that returns from a terminating game action may reach a bare
    // popret. The host result is not an extra value on the operand stack.
    EmcVmSession empty{EmcVm(compile("[Unit]\n[Carryall]\nexecute Destroy\npopret (Return)\n"))};
    check(empty.function() == 15, "Unit destruction slot");
    reject([&] { empty.resume(1); }, "Empty top-level return after a host call");
    check(!empty.function(), "Failure left a stale pending function");

    auto custom = compile("[Team]\n[Normal]\nexecute Delay\n");
    custom.erase(custom.begin() + 20, custom.begin() + 22);
    custom[7] -= 2;
    custom[19] -= 2;
    const EmcVm unknown(custom);
    check(unknown.type() == script_INVALID && unknown.run(0, 1,
          [](uint16_t slot, EmcVmState& state){ state.returnValue = slot + 1; }).returnValue == 1,
          "Raw callbacks lost support for custom tables");
    reject([&] { (void)EmcVmSession(unknown); }, "Guessed a custom script type");
}
}
int main() try
{
    checkFunctionTable("[Team]\n[Normal]\n", 15, 14);
    checkFunctionTable("[Build]\n[Concrete]\n", 25, 1);
    checkFunctionTable("[Unit]\n[Carryall]\n", 64, 21);
    checkSessions();
    const auto simple=compile(
        "[Team]\n[Normal]\npush 42\npopret (Return)\n");
    const eastwood::EmcVm first(simple);
    check(first.entryCount()==6,"Expected six Team entry points");
    const auto result=first.run();
    check(result.returnValue==42 && result.stack.empty() &&
          result.executed==2,"Immediate stack result");

    const eastwood::EmcVm registers(compile(
        "[Team]\n[Normal]\npushWord 4660\npopreg 3\npushreg 3\npopret (Return)\n"));
    const auto value=registers.run();
    check(value.returnValue==4660 && value.registers[3]==4660,
          "PushWord/register round trip");

    const eastwood::EmcVm arithmetic(compile(
        "[Team]\n[Normal]\npush 3\npush 7\nevaluate Add\npopret (Return)\n"));
    check(arithmetic.run().returnValue==10,"Arithmetic evaluation");

    const eastwood::EmcVm branch(compile(
        "[Team]\n[Normal]\npush 0\nifnotgoto done\npush 99\n"
        "done:\npush 7\npopret (Return)\n"));
    check(branch.run().returnValue==7,"Conditional control flow");

    const auto run=[](const std::string& body) {
        return eastwood::EmcVm(compile("[Team]\n[Normal]\n"+body)).run();
    };
    check(run("push 8\nspsub 2\nspadd 2\npopret (Return)\n").returnValue==8,
          "Stack pointer direction");
    check(run("push 7\npopret\npush 13\npopret (Return)\n").returnValue==13,
          "Plain popret must continue execution");
    check(run("setreturn 1024\npushOp 0\npopret (Return)\n").returnValue==1024,
          "setreturn word and pushOp 0");
    check(run("push 255\npopret (Return)\n").returnValue==65535,
          "Signed byte immediate");
    check(run("pushWord 255\npopret (Return)\n").returnValue==255,
          "Unsigned word literal");
    check(run("push 0\npush 1\nevaluate IfEither\npopret (Return)\n").returnValue==0 &&
          run("push 0\npush 1\nevaluate IfEither1\npopret (Return)\n").returnValue==1,
          "Logical AND/OR must differ");
    check(run("push 255\npush 1\nevaluate CompareGreaterEqual\npopret (Return)\n").returnValue==1 &&
          run("push 255\npush 1\nevaluate ShiftRight\npopret (Return)\n").returnValue==65535,
          "Signed comparison and arithmetic right shift");
    check(run("push 0\nnegate 0\npopret (Return)\n").returnValue==1 &&
          run("push 3\nnegate 1\npopret (Return)\n").returnValue==65533 &&
          run("push 3\nnegate 2\npopret (Return)\n").returnValue==65532,
          "Logical, arithmetic and bitwise unary operations");

    // The outer call uses a local and passes its value to an inner call.
    // The inner call updates its caller's argument and the return register.
    const auto nested=compile(
        "[Team]\n[Normal]\npush 20\npushOp 1\ngoto outer\n"
        "spadd 1\npushOp 0\npopret (Return)\n"
        "outer:\nspsub 1\npushframePluArg 1\npush 1\nevaluate Add\n"
        "popframeMinArg 1\npushframeMinArg 1\npushOp 1\ngoto inner\n"
        "pushOp 0\nevaluate Add\npopret\nspadd 1\npopret (Return)\n"
        "inner:\npushframePluArg 1\npush 1\nevaluate Add\npopframePluArg 1\n"
        "setreturn 20\npopret (Return)\n");
    const auto framed=eastwood::EmcVm(nested).run();
    check(framed.returnValue==42 && framed.stack.empty(),"Nested EMC frame restoration");
    std::istringstream encoded(std::string(nested.begin(),nested.end()));
    std::ostringstream listing;
    eastwood::EmcFileDisassemble disassembler(encoded,listing);
    check(disassembler.execute() && compile(listing.str())==nested,
          "Nested frame bytecode round trip");
    check(run("push 3\npush 7\nreturn\npushOp 0\npopret (Return)\n").returnValue==7,
          "Stacked return address");
    reject([&]{ (void)run("pushframeMinArg 1\n"); },"Missing local accepted");
    reject([&]{ (void)run("pushOp 1\ngoto fn\nreturn\nfn:\npushframePluArg 1\n"); },
           "Missing argument accepted");
    reject([&]{ (void)run("pushOp 1\ngoto fn\nreturn\nfn:\nspadd 1\n"); },
           "Frame underflow accepted");
    reject([&]{ (void)run("fn:\npushOp 1\ngoto fn\npopret (Return)\n"); },
           "Unbounded frame recursion accepted");
    reject([&]{ (void)run("push 3\nnegate 3\n"); },"Unknown unary mode accepted");
    reject([&]{ (void)run("push 1\npush 0\nevaluate Divide\n"); },"Division by zero accepted");

    const eastwood::EmcVm infinite(compile(
        "[Team]\n[Normal]\nagain:\ngoto again\n"));
    reject([&] { (void)infinite.run(0,32); },"Runaway script not capped");

    const eastwood::EmcVm callback(compile(
        "[Team]\n[Normal]\nexecute Delay\npush 5\npopret (Return)\n"));
    reject([&] { (void)callback.run(); },"Missing host callback accepted");
    unsigned invoked=0;
    const auto withCallback=callback.run(0,100,
        [&](uint16_t, eastwood::EmcVmState&) { ++invoked; });
    check(invoked==1 && withCallback.returnValue==5,"Host callback invocation");

    reject([&] { (void)first.run(100); },"Out-of-range entry accepted");
    check(first.run(0,2).executed==2,"Exact instruction budget rejected");
    reject([&] { (void)first.run(0,1); },"Instruction budget overrun");
    reject([&] { (void)first.run(0,0); },"Zero instruction budget accepted");
    auto broken=simple;
    broken.pop_back();
    reject([&] { (void)eastwood::EmcVm(broken); },"Truncated EMC file accepted");
    broken=simple;
    broken[0]='X';
    reject([&] { (void)eastwood::EmcVm(broken); },"Invalid EMC magic accepted");
    const eastwood::EmcVm underflow(compile(
        "[Team]\n[Normal]\npopret (Return)\n"));
    reject([&] { (void)underflow.run(); },"Operand stack underflow accepted");
    reject([&]{ (void)run("pushWord 1\npush 7\nreturn\n"); },
           "Stacked return into a word operand accepted");
    reject([&]{ (void)run("pushOp 1\npush 0\npopret (Return)\n"); },
           "Call without a compact jump accepted");
    const eastwood::EmcVm popCaller(compile(
        "[Team]\n[Normal]\npush 8\npushOp 1\ngoto f\npopret (Return)\n"
        "f:\nexecute Delay\npopret (Return)\n"));
    reject([&] {
        (void)popCaller.run(0,10,[](uint16_t,eastwood::EmcVmState& state){state.stack.clear();});
    },"Callback removed caller data");
    check(popCaller.run(0,10,[](uint16_t,eastwood::EmcVmState&){}).returnValue==8,
          "Frame state leaked between runs");
    auto invalidTarget=compile(
        "[Team]\n[Normal]\npush 1\nifnotgoto done\ndone:\npush 1\npopret (Return)\n");
    invalidTarget[45]=2; // Point to the second word of ifnotgoto, even though untaken.
    reject([&]{ (void)eastwood::EmcVm(invalidTarget); },"Branch into operand accepted");
    auto conflicting=simple;
    conflicting[40]|=0x20; // A byte operand takes precedence over a word operand.
    conflicting[23]=1;
    check(eastwood::EmcVm(conflicting).run().returnValue==42,
          "Decoder and instruction boundary scanner disagree");
    reject([&] {
        (void)callback.run(0,2,[](uint16_t,eastwood::EmcVmState& state){state.executed=0;});
    },"A callback reset the instruction budget");
    reject([&] {
        (void)callback.run(0,10,[](uint16_t,eastwood::EmcVmState& state){state.stack.resize(1025);});
    },"A callback exceeded the stack limit");

    const auto invalidSource=[](const std::string& code) {
        try { (void)compile("[Team]\n[Normal]\n"+code); }
        catch (const eastwood::FileException&) { return true; }
        return false;
    };
    check(invalidSource("execute UnknownFunction\n") && invalidSource("evaluate Missing\n") &&
          invalidSource("pushreg 256\n") && invalidSource("pushWord 65536\n"),
          "Invalid assembly operands accepted");
    for (uint8_t opcode : {0x1f,0x4e,0x51}) {
        auto malformed=simple;
        malformed[40]=opcode;
        malformed[41]=255;
        std::istringstream bytes(std::string(malformed.begin(),malformed.end()));
        std::ostringstream out;
        try {
            eastwood::EmcFileDisassemble invalid(bytes,out);
            (void)invalid.execute();
            throw std::runtime_error("Invalid EMC table index accepted");
        } catch (const eastwood::FileException&) {}
    }
    std::puts("EMC interpreter, call frames and tool round trips passed");
    return 0;
} catch(const eastwood::Exception& e) {
    std::fprintf(stderr,"EMC tool: %s\n",e.getMessage().c_str());
    return 1;
} catch(const std::exception& e) {
    std::fprintf(stderr,"EMC VM: %s\n",e.what());
    return 1;
}
