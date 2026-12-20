/*
 * This file is part of openfx-arena <https://github.com/NatronGitHub/openfx-arena>,
 * Copyright (C) 2016 INRIA
 *
 * openfx-arena is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as published
 * by the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * openfx-arena is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with openfx-arena.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
*/

/*
 * The first-character cascading menus of Natron: each option is listed as "x/<name>", x the first
 * character of the name, which Natron shows as a submenu. The plug-ins build these options with
 * cascadeOption(), and remove the prefix with stripCascadePrefix() to get the name back (font
 * families in Text, Polaroid and TextOFX, ICC profiles in ReadPSD), or read an option's name
 * with cascadeOptionName().
 */

#ifndef Arena_CascadeMenu_h
#define Arena_CascadeMenu_h

#include <cstddef>
#include <string>

// The length in bytes of the first character of a UTF-8 string: its first byte and the
// continuation bytes (10xxxxxx) after it, at most 3.
inline std::size_t
firstCharLength(const std::string& s)
{
    std::size_t n = s.empty() ? 0 : 1;
    while (n < s.length() && n < 4 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) {
        ++n;
    }
    return n;
}

// "x/<name>", x the first character of name (one to four bytes: a lone first byte of "É" would be
// an invalid submenu name)
inline std::string
cascadeOption(const std::string& name)
{
    return name.substr(0, firstCharLength(name)) + "/" + name;
}

// removes the "x/" prefix of a cascadeOption(), if option has one: an option without a prefix
// ("None", or a font family string that the user typed) stays as it is
inline void
stripCascadePrefix(std::string& option)
{
    const std::size_t n = firstCharLength(option);
    if (option.length() > n + 1 && option[n] == '/') {
        option.erase(0, n + 1);
    }
}

// the name of option index of menu (an OFX::ChoiceParam; a template, so that this header needs no
// OFX header): the option, without its "x/" prefix if prefixed, i.e. if the options were built with
// cascadeOption() (in Natron). index must be an option of menu.
template<class ChoiceParam>
std::string
cascadeOptionName(const ChoiceParam& menu,
                  int index,
                  bool prefixed)
{
    std::string option;
    menu.getOption(index, option);
    if (prefixed) {
        stripCascadePrefix(option);
    }

    return option;
}

#endif // Arena_CascadeMenu_h
