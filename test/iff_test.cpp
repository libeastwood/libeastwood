#include <eastwood/IffFile.h>

#include <iostream>
#include <sstream>
#include <string>

int traversal()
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
    return 0;
}

bool oddLeafTraversal(bool padded)
{
    constexpr char paddedForm[] =
        "FORM\x00\x00\x00\x18" "SNAP"
        "TEXT\x00\x00\x00\x01\x42\x00"
        "ANNO\x00\x00\x00\x01\x47\x00";
    constexpr char unpaddedForm[] =
        "FORM\x00\x00\x00\x16" "SNAP"
        "TEXT\x00\x00\x00\x01\x42"
        "ANNO\x00\x00\x00\x01\x47";
    const auto input = padded ? std::string(paddedForm, sizeof(paddedForm) - 1)
                              : std::string(unpaddedForm, sizeof(unpaddedForm) - 1);
    std::istringstream source(input, std::ios::binary);
    eastwood::IffFile file(source);
    const auto first = file.getChunk();
    const auto second = file.next();
    const auto eof = std::istream::traits_type::eof();
    return first && first->id == eastwood::ID_TEXT && first->size == 1 &&
           second && second->id == eastwood::ID_ANNO && second->size == 1 &&
           second->get() == 0x47 && second->get() == eof &&
           !file.next() && first->get() == 0x42 && first->get() == eof;
}

int main()
{
    if (traversal() != 0 || !oddLeafTraversal(false) || !oddLeafTraversal(true)) {
        std::cerr << "Odd IFF payload, padding, or sibling traversal changed\n";
        return 1;
    }
}
