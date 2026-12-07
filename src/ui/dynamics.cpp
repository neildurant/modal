// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/dynamics.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <utility>

namespace modal::ui
{

namespace
{

constexpr std::array kDynamics{
    std::pair{std::string_view{"ppp"}, 16}, std::pair{std::string_view{"pp"}, 32},
    std::pair{std::string_view{"p"}, 48},   std::pair{std::string_view{"mp"}, 64},
    std::pair{std::string_view{"mf"}, 80},  std::pair{std::string_view{"f"}, 96},
    std::pair{std::string_view{"ff"}, 112}, std::pair{std::string_view{"fff"}, 127},
};

} // namespace

std::vector<std::string> dynamicChoices()
{
    std::vector<std::string> found;
    for (const auto& [name, velocity] : kDynamics)
        found.push_back(std::to_string(velocity) + " " + std::string{name});
    return found;
}

std::optional<std::uint8_t> parseVelocity(std::string_view text)
{
    const auto words = [&]
    {
        std::vector<std::string> found;
        std::size_t at = 0;
        while ((at = text.find_first_not_of(' ', at)) != std::string_view::npos)
        {
            const auto end = std::min(text.find(' ', at), text.size());
            std::string word;
            for (const char c : text.substr(at, end - at))
                word.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            found.push_back(std::move(word));
            at = end;
        }
        return found;
    }();
    const auto dynamic = [](const std::string& word) -> std::optional<int>
    {
        const auto found =
            std::ranges::find(kDynamics, word, &decltype(kDynamics)::value_type::first);
        return found == kDynamics.end() ? std::nullopt : std::optional{found->second};
    };
    if (words.empty() || words.size() > 2)
        return std::nullopt;
    int velocity = 0;
    const auto& first = words.front();
    const auto [end, error] = std::from_chars(first.data(), first.data() + first.size(), velocity);
    if (error == std::errc{} && end == first.data() + first.size())
    {
        // A number, perhaps with the dynamic it was offered with.
        if (velocity < 1 || velocity > 127 || (words.size() == 2 && !dynamic(words[1])))
            return std::nullopt;
        return static_cast<std::uint8_t>(velocity);
    }
    const auto named = dynamic(first);
    if (!named || words.size() != 1)
        return std::nullopt;
    return static_cast<std::uint8_t>(*named);
}

} // namespace modal::ui
