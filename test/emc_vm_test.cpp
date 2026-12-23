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

// Recompute the checksum independently so malformed fields reach the decoder.
void reseal(std::vector<uint8_t>& bytes)
{
    uint32_t crc = 0xffffffffu;
    for (std::size_t i = 0; i < bytes.size() - 4; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
    }
    for (unsigned i = 0; i < 4; ++i)
        bytes[bytes.size() - 1 - i] = static_cast<uint8_t>((~crc) >> (8 * i));
}

void checkSnapshots()
{
    using namespace eastwood;
    // Frozen v1 example. Team, six entries at zero, one execute, slot zero.
    std::vector<uint8_t> golden{'E','V','M','S',0,1,0,0,0,1,0,0,
        0,0,0,0,0,0,0,1, 0,0,0,0,0,1,0x86,0xa0};
    golden.resize(64);
    golden.insert(golden.end(), {'F','O','R','M',0,0,0,34,'E','M','C','2','O','R','D','R',
        0,0,0,12, 0,0,0,0,0,0,0,0,0,0,0,0, 'D','A','T','A',0,0,0,2,0x4e,0,
        0x12,0xcd,0x70,0x73});
    auto last = EmcVmSession::restore(golden);
    check(last.function() == 0 && last.serialize() == golden, "Changed v1 encoding");
    last.resume(42);
    auto done = EmcVmSession::restore(last.serialize());
    check(!done.function() && done.state().returnValue == 42, "Final execute replayed");
    reject([&] { done.resume(1); }, "Completed session resumed");

    const EmcVm vm(compile(
        "[Team]\n[Normal]\npushWord 4660\npopreg 15\npush 9\npushOp 1\ngoto outer\n"
        "spadd 1\npushOp 0\npopret (Return)\n"
        "outer:\npush 17\npushOp 1\ngoto inner\nspadd 1\npopret (Return)\n"
        "inner:\nsetreturn 77\npushWord 65535\nexecute Delay\nspadd 1\n"
        "pushOp 0\npushframePluArg 1\nevaluate Add\nexecute Null\nspadd 1\npopret (Return)\n"));
    EmcVmSession live(vm, 0, 99);
    const auto saved = live.serialize();
    auto peer = EmcVmSession::restore(saved, 99, &vm);
    check(peer.function() == 0 && peer.argument(1) == 65535 &&
          peer.state().registers[15] == 4660 && peer.state().returnValue == 77 &&
          peer.serialize() == saved, "Initial snapshot");
    reject([&] { (void)peer.argument(2); }, "Restored peek crossed a frame");
    for (uint16_t reply : {5, 4321}) {
        live.resume(reply);
        peer.resume(reply);
        check(live.serialize() == peer.serialize(), "Restored peer diverged");
        peer = EmcVmSession::restore(peer.serialize());
        if (reply == 5)
            check(peer.function() == 14 && peer.argument(1) == 22, "Lost caller operand");
    }
    check(!peer.function() && peer.state().returnValue == 4321 &&
          peer.state().stack.empty(), "Nested early return not preserved");
    auto moved = std::move(peer);
    reject([&] { (void)peer.serialize(); }, "Saved moved-from session");

    // Fill all 1024 stack words exactly, including an empty caller's frame.
    // Word-form pushOp, stack adjustments and execute exercise two-word PCs.
    const uint8_t fullImage[] = {'F','O','R','M',0,0,0,56,'E','M','C','2','O','R','D','R',
        0,0,0,12, 0,0,0,0,0,0,0,0,0,0,0,0, 'D','A','T','A',0,0,0,24,
        0x22,0,0,1, 0x80,5, 0x43,3, 0x48,1, 0x2d,0,3,254, 0x2e,0,0,0,
        0x2c,0,3,254, 0x48,1};
    const EmcVm full(fullImage);
    const auto maxBudget = (std::numeric_limits<std::size_t>::max)();
    auto deep = EmcVmSession::restore(EmcVmSession(full, 0, maxBudget).serialize());
    check(deep.argument(1022) == 0 && deep.state().stack.size() == 1022,
          "Full stack snapshot");
    reject([&] { (void)EmcVmSession::restore(deep.serialize(), maxBudget - 1); },
           "Truncated budget");
    deep.resume(2);
    check(deep.state().returnValue == 3 && !deep.function(), "Lost empty caller frame");

    const EmcVm loop(compile("[Team]\n[Normal]\nagain:\nexecute Null\ngoto again\n"));
    auto limited = EmcVmSession::restore(EmcVmSession(loop, 0, 3).serialize());
    limited.resume(0);
    limited = EmcVmSession::restore(limited.serialize());
    check(limited.state().executed == 3, "Lost cumulative instruction count");
    reject([&] { limited.resume(0); }, "Restoring replenished budget");
    reject([&] { (void)limited.serialize(); }, "Saved failed session");
    reject([&] { (void)EmcVmSession::restore(saved, 98); }, "Host budget bypass");
    reject([&] { (void)EmcVmSession::restore(saved, 99, &loop); }, "Wrong Team program");

    const auto invalid = [](std::span<const uint8_t> data) {
        try { (void)EmcVmSession::restore(data); }
        catch (const std::invalid_argument&) { return; }
        throw std::runtime_error("Invalid snapshot accepted");
    };
    for (std::size_t i = 0; i < saved.size(); ++i) {
        invalid(std::span(saved).first(i));
        auto bad = saved;
        bad[i] ^= 1;
        invalid(bad);
    }
    auto extra = saved;
    extra.insert(extra.end() - 4, 0);
    reseal(extra);
    invalid(extra);
    invalid(std::vector<uint8_t>(70000));
    const auto mutate = [&](std::size_t offset, uint16_t word) {
        auto bad = saved;
        bad.at(offset) = static_cast<uint8_t>(word >> 8);
        bad.at(offset + 1) = static_cast<uint8_t>(word);
        reseal(bad);
        invalid(bad);
    };
    mutate(0, 0);       // signature
    mutate(4, 2);       // unknown version
    mutate(6, 1);       // valid slot, wrong execute
    mutate(6, 0xffff);  // completed with live frames
    mutate(8, 1);       // inside pushWord
    mutate(8, 65535);
    mutate(18, 0);      // no instructions executed
    mutate(18, 100);    // exceeds original limit
    mutate(26, 0);      // zero limit
    mutate(28, 1021);   // stack plus two frames exceeds 1024
    mutate(30, 513);
    // Three operand words, two frames, then the embedded program.
    mutate(70, 4);      // base past stack
    mutate(72, 1);      // return into operand
    mutate(74, 0);      // decreasing frame bases
    mutate(76, 2);      // boundary, but not a call continuation
    mutate(78, 0);      // damaged FORM
    mutate(98, 1);      // illegal entry point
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
        session = eastwood::EmcVmSession::restore(session.serialize());
        check(session.function() == id && session.type() == disassembler.type(),
              "Restored the wrong table or slot");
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
    checkSnapshots();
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
