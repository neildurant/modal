// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/key_notation.hpp>
#include <modal/ui/keymap.hpp>

#include <algorithm>
#include <iterator>
#include <tuple>
#include <utility>
#include <variant>

namespace modal::ui
{

namespace
{

auto order(const Key& key)
{
    return std::tuple{key.character, key.named, key.modifiers};
}

} // namespace

bool Keymap::KeysLess::operator()(std::span<const Key> a, std::span<const Key> b) const
{
    return std::ranges::lexicographical_compare(a, b, [](const Key& x, const Key& y)
                                                { return order(x) < order(y); });
}

std::string Keymap::bind(Mode mode, std::string_view keys, Binding binding)
{
    auto parsed = parseKeys(keys);
    if (auto* error = std::get_if<std::string>(&parsed))
    {
        return std::move(*error);
    }
    bind(mode, std::move(std::get<std::vector<Key>>(parsed)), std::move(binding));
    return {};
}

void Keymap::bind(Mode mode, std::vector<Key> keys, Binding binding)
{
    if (std::ranges::find(sections_, binding.section) == sections_.end())
    {
        sections_.push_back(binding.section);
    }
    auto& bound = modes_[static_cast<std::size_t>(mode)][std::move(keys)];
    std::erase_if(bound, [&](const Binding& b) { return b.command == binding.command; });
    bound.push_back(std::move(binding));
}

bool Keymap::unbind(Mode mode, const std::vector<Key>& keys)
{
    return modes_[static_cast<std::size_t>(mode)].erase(keys) > 0;
}

Keymap Keymap::resolved(const std::function<bool(const std::string& command)>& here) const
{
    Keymap one = *this;
    for (auto& mode : one.modes_)
    {
        for (auto& [keys, bound] : mode)
        {
            if (bound.size() == 1)
            {
                continue; // nothing to choose between
            }
            const auto it = std::ranges::find_if(bound.rbegin(), bound.rend(),
                                                 [&](const Binding& b) { return here(b.command); });
            const Binding chosen = it != bound.rend() ? *it : bound.back();
            bound.assign(1, chosen);
        }
    }
    return one;
}

std::vector<std::pair<std::vector<Key>, Binding>> Keymap::bindings(Mode mode) const
{
    std::vector<std::pair<std::vector<Key>, Binding>> all;
    for (const auto& [keys, bound] : modes_[static_cast<std::size_t>(mode)])
    {
        for (const auto& binding : bound)
        {
            all.emplace_back(keys, binding);
        }
    }
    return all;
}

void Keymap::group(Mode mode, std::vector<Key> keys, std::string title)
{
    groups_[static_cast<std::size_t>(mode)].insert_or_assign(std::move(keys), std::move(title));
}

std::string Keymap::groupTitle(Mode mode, std::span<const Key> keys) const
{
    const auto& groups = groups_[static_cast<std::size_t>(mode)];
    const auto it = groups.find(keys);
    return it == groups.end() ? std::string{} : it->second;
}

std::vector<std::pair<std::vector<Key>, std::string>> Keymap::groups(Mode mode) const
{
    const auto& groups = groups_[static_cast<std::size_t>(mode)];
    return {groups.begin(), groups.end()};
}

Keymap::Match Keymap::match(Mode mode, std::span<const Key> keys) const
{
    const auto& bindings = modes_[static_cast<std::size_t>(mode)];
    const auto wanted = keys;
    Match match;
    auto it = bindings.lower_bound(wanted);
    if (it != bindings.end() && std::ranges::equal(it->first, wanted))
    {
        match.binding = &it->second.back();
        ++it;
    }
    // Longer sequences starting with these keys sort straight after them.
    match.longer = it != bindings.end() && it->first.size() > wanted.size() &&
                   std::ranges::equal(wanted, std::span{it->first}.first(wanted.size()));
    return match;
}

KeyDispatcher::KeyDispatcher(std::int64_t timeout)
    : timeout_(timeout)
{
}

void KeyDispatcher::clear()
{
    count_ = 0;
    keys_.clear();
    deadline_.reset();
}

std::vector<Action> KeyDispatcher::key(const Keymap& keymap, Mode mode, const Key& typed,
                                       std::int64_t now)
{
    // The leader setting's key is <leader> in bindings, where keys are mapped to commands.
    const bool leads =
        mode == Mode::Normal || mode == Mode::Visual || mode == Mode::OperatorPending;
    const auto key = leads && typed == leader_ ? Key::of(NamedKey::Leader) : typed;
    unbound_.clear();
    if (key == Key::of(NamedKey::Escape) && (count_ > 0 || !keys_.empty()))
    {
        clear();
        return {};
    }
    const char32_t c = key.character;
    const bool digit =
        key.named == NamedKey::None && key.modifiers == kNoModifiers && c >= U'0' && c <= U'9';
    const bool counts =
        mode == Mode::Normal || mode == Mode::Visual || mode == Mode::OperatorPending;
    if (keys_.empty() && counts && digit && (c != U'0' || count_ > 0))
    {
        count_ = std::min(count_ * 10 + static_cast<int>(c - U'0'), kMaxCount);
        return {};
    }

    if (keys_.empty())
    {
        mode_ = mode;
    }
    keys_.push_back(key);
    const auto match = keymap.match(mode_, keys_);
    const auto takes = [this](const Binding* binding)
    { return binding != nullptr && takesCharacter_ && takesCharacter_(binding->command); };
    if (match.longer)
    {
        // Wait for the next key, or only so long if these keys are a binding already, unless
        // it takes the next key as its character.
        deadline_ = match.binding != nullptr && !takes(match.binding)
                        ? std::optional{now + timeout_}
                        : std::nullopt;
        return {};
    }
    if (match.binding != nullptr)
    {
        std::vector<Action> actions{{match.binding->command, count_}};
        clear();
        return actions;
    }

    // These keys continue no binding: run the keys before the last if they're one, then
    // take the last afresh; or else give them all up, the last too, rather than take it
    // apart from the keys it was typed after (dat, with no at, isn't d and then t).
    const auto* before = keys_.size() > 1
                             ? keymap.match(mode_, std::span{keys_}.first(keys_.size() - 1)).binding
                             : nullptr;
    if (before == nullptr)
    {
        auto given = std::move(keys_);
        clear();
        unbound_ = std::move(given);
        return {};
    }
    if (takes(before))
    {
        std::vector<Action> actions{
            {.command = before->command, .count = count_, .after = typed, .withAfter = true}};
        clear();
        return actions;
    }
    std::vector<Action> actions{{before->command, count_}};
    clear();
    auto more = this->key(keymap, mode, typed, now);
    actions.insert(actions.end(), more.begin(), more.end());
    return actions;
}

std::vector<Action> KeyDispatcher::timeout(const Keymap& keymap, std::int64_t now)
{
    if (!deadline_ || now < *deadline_)
    {
        return {};
    }
    std::vector<Action> actions;
    if (const auto* binding = keymap.match(mode_, keys_).binding)
    {
        actions.push_back({binding->command, count_});
    }
    clear();
    return actions;
}

std::string KeyDispatcher::pending() const
{
    std::vector<Key> keys;
    std::ranges::transform(keys_, std::back_inserter(keys),
                           [this](const Key& k) { return typed(k); });
    return (count_ > 0 ? std::to_string(count_) : std::string{}) + formatKeys(keys);
}

} // namespace modal::ui
