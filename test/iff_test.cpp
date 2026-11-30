#include <eastwood/IffFile.h>

#include <iostream>
#include <sstream>
#include <string>

int main()
{
    // Two adjacent top-level groups. The first has a nested populated
    // group, an empty group and then a sibling leaf.
    constexpr char encoded[] =
        "FORM\x00\x00\x00\x30" "XDIR"
        "LIST\x00\x00\x00\x0e" "XMID"
        "INFO\x00\x00\x00\x02\x02\x00"
        "LIST\x00\x00\x00\x04" "XMID"
        "INFO\x00\x00\x00\x02\x01\x00"
        "CAT \x00\x00\x00\x0e" "XMID"
        "EVNT\x00\x00\x00\x02\x09\x0a";

    std::istringstream source(std::string(encoded, sizeof(encoded) - 1), std::ios::binary);
    eastwood::IffFile file(source);
    const auto first = file.getChunk();
    if (!first || first->id != eastwood::ID_INFO || file.getLevels() != 2 ||
        file.getType() != eastwood::ID_LIST || file.getGroupType(-2) != eastwood::ID_XDIR)
        return 1;

    const auto sibling = file.next();
    if (!sibling || sibling->id != eastwood::ID_INFO || sibling->getU16LE() != 1 ||
        file.getLevels() != 1 || file.getType() != eastwood::ID_FORM)
        return 1;

    const auto last = file.next();
    if (!last || last->id != eastwood::ID_EVNT || last->get() != 9 ||
        file.getLevels() != 1 || file.getType() != eastwood::ID_CAT ||
        file.next() || file.next() || file.getChunk() || file.getLevels() != 0 ||
        first->getU16LE() != 2) {
        std::cerr << "IFF traversal or retained chunk data changed\n";
        return 1;
    }
}
