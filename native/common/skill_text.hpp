// Puts a co-op effect into the game's own description of a skill, without the game, so that it can be tested alone. Used by ui/skill_texts.cpp.
#pragma once

#include <algorithm>
#include <string>
#include <string_view>

namespace e33::skill_text {

// "Consumes <icon> to deal increased damage." + "and ..." : the sentence that holds "word" goes on with "join", so the game's own icon and
// colours stay. Without such a sentence "line" becomes a paragraph of its own.
inline std::string with_effect(std::string game, std::string_view word, std::string_view join, std::string_view line)
{
    if (!word.empty() && !join.empty())
        if (const size_t at = game.rfind(word); at != std::string::npos)
            for (size_t p = game.find_first_of(".\r\n", at);; p = game.find_first_of(".\r\n", p + 1)) {
                if (p == std::string::npos) return game + " " + std::string(join);   // many of the game's sentences end without a full stop
                if (game[p] != '.' || p + 1 == game.size() || game[p + 1] == ' ' || game[p + 1] == '\r' || game[p + 1] == '\n') return game.insert(p, " " + std::string(join));
            }
    while (!game.empty() && (game.back() == '\n' || game.back() == '\r' || game.back() == ' ')) game.pop_back();
    return game + "\n" + std::string(line);
}

// The game's own words changed where the effect itself is another one. false: not there (another language).
inline bool replace(std::string& game, std::string_view from, std::string_view to)
{
    const size_t at = from.empty() ? std::string::npos : game.find(from);
    if (at == std::string::npos) return false;
    game.replace(at, from.size(), to);
    return true;
}

// One more short sentence at the end of the first paragraph: the box in a fight shows only a few lines, so a paragraph of its own could fall off.
inline std::string in_first_paragraph(std::string game, std::string_view sentence)
{
    size_t at = std::min(game.find_first_of("\r\n"), game.size());
    while (at > 0 && game[at - 1] == ' ') --at;
    return game.insert(at, (at ? " " : "") + std::string(sentence));
}

} // namespace e33::skill_text
