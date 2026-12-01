// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/list_chooser.hpp>

namespace modal::ui
{

ListChooser::Outcome ListChooser::key(std::string_view command, const Key& key)
{
    if (command == "panic")
        return Outcome::Panic;
    if (command == "command-line-cancel")
        return Outcome::Closed;
    if (command == "command-line-run")
        return list_.chosen() ? Outcome::Chosen : Outcome::NoMatch;
    if (!list_.run(command) && key.named == NamedKey::None && (key.modifiers & (kCtrl | kAlt)) == 0)
        list_.type(key.character);
    return Outcome::Kept;
}

} // namespace modal::ui
