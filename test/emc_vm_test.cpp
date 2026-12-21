#include <eastwood/EmcVm.h>
#include <eastwood/EmcFileAssemble.h>
#include <cstdint>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <string>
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
}
int main() try
{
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
    std::puts("EMC sandboxed interpreter tests passed");
    return 0;
} catch(const std::exception& e) {
    std::fprintf(stderr,"EMC VM: %s\n",e.what());
    return 1;
}
