// Puts a co-op effect into the game's own description of a skill, without the game, so that it can be tested alone. Used by ui/skill_texts.cpp.
#pragma once

#include <initializer_list>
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

// The game's own coloured word in one of its texts, tag and all: the first <keyword id="...">...</> around one of "words". "": none.
inline std::string keyword_of(std::string_view text, std::initializer_list<std::string_view> words)
{
    for (size_t at = text.find("<keyword "); at != std::string_view::npos; at = text.find("<keyword ", at + 1)) {
        const size_t open = text.find('>', at), end = text.find("</>", at);
        if (open == std::string_view::npos || end == std::string_view::npos || end < open) continue;
        const std::string_view inner = text.substr(open + 1, end - open - 1);
        for (auto w : words) if (inner.find(w) != std::string_view::npos) return std::string(text.substr(at, end + 3 - at));
    }
    return {};
}

} // namespace e33::skill_text
