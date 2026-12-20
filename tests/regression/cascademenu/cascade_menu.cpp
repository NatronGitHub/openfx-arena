/*
 * cascade_menu: the options of Natron's cascading menus (Magick/CascadeMenu.h).
 *
 * Text, Polaroid and TextOFX took the first byte of a font family as its submenu (#390; ReadPSD's
 * ICC menus had the same fix in #384): a family whose first character is not ASCII (UTF-8 bytes
 * 0x80 and up) was listed under a lone first byte, an invalid UTF-8 string that Natron shows as
 * the replacement character U+FFFD, shared by every family with the same first byte. The prefix
 * is now the first character. An ASCII name must keep the option it had before (the same prefix
 * and the same strip), so that saved projects keep their fonts, and an option built the old way
 * must still strip to its name. cascadeOptionName() reads an option of a menu, stripped if its
 * options were built with cascadeOption().
 *
 * Exit status: 0 if every check passes, 1 otherwise (each failure is printed).
 */

#include <cstdio>
#include <string>

#include "CascadeMenu.h"

namespace {

int failures = 0;

void
check(bool ok, const char* what, const std::string& name)
{
    if (!ok) {
        std::printf("FAIL %s: \"%s\"\n", what, name.c_str());
        ++failures;
    }
}

// the options built and stripped before: the first byte
std::string
oldOption(const std::string& name)
{
    std::string option(1, name[0]);
    return option + "/" + name;
}

void
oldStrip(std::string& option)
{
    if (option.length() > 2 && option[1] == '/') {
        option.erase(0, 2);
    }
}

// a Choice param's getOption(), for cascadeOptionName()
struct Menu
{
    const char* const* options;

    void getOption(int index, std::string& option) const { option = options[index]; }
};

} // namespace

int
main()
{
    // ASCII names: the same options as before, and the same strip (a typed name included)
    const char* ascii[] = { "Arial", "A", "Ab", "A/b", "/b", "//", "None", "sans-serif", "DejaVu Sans" };
    for (const char* n : ascii) {
        const std::string name(n);
        check(cascadeOption(name) == oldOption(name), "ASCII option differs from the old one", name);
        std::string option = cascadeOption(name);
        stripCascadePrefix(option);
        check(option == name, "ASCII option doesn't strip back to its name", name);
        std::string typed = name, oldTyped = name;
        stripCascadePrefix(typed);
        oldStrip(oldTyped);
        check(typed == oldTyped, "ASCII typed name strips differently from before", name);
    }

    // UTF-8 names whose first character has 2, 3 and 4 bytes: the prefix is that character
    const struct {
        const char* name;
        const char* option;
    } utf8[] = {
        { "\xC3\x89lan", "\xC3\x89/\xC3\x89lan" },                        // "Élan"
        { "\xE6\x80\x9D\xE6\xBA\x90", "\xE6\x80\x9D/\xE6\x80\x9D\xE6\xBA\x90" },// "思源"
        { "\xF0\x9D\x94\x84" "bc", "\xF0\x9D\x94\x84/\xF0\x9D\x94\x84" "bc" },// "𝔄bc"
        { "\xC3\x89", "\xC3\x89/\xC3\x89" },                              // "É" alone
    };
    for (const auto& c : utf8) {
        const std::string name(c.name);
        check(cascadeOption(name) == c.option, "UTF-8 option", name);
        std::string option = cascadeOption(name);
        stripCascadePrefix(option);
        check(option == name, "UTF-8 option doesn't strip back to its name", name);
        // a name without a prefix (typed in the Font family string) stays as it is
        std::string typed = name;
        stripCascadePrefix(typed);
        check(typed == name, "UTF-8 name without a prefix was changed", name);
    }

    // malformed input, and the options built before the fix: stripCascadePrefix(in) gives out
    const struct {
        const char* in;
        const char* out;
    } edge[] = {
        { "", "" },
        { "/", "/" },
        { "\x80/x", "x" },                                                // a lone continuation byte
        { "\xC3/abc", "abc" },                                            // a truncated sequence
        { "\xC3/\xC3\x89lan", "\xC3\x89lan" },                            // the old option of "Élan"
        { "\xE6/\xE6\x80\x9D\xE6\xBA\x90", "\xE6\x80\x9D\xE6\xBA\x90" },  // the old option of "思源"
        { "\xF0\x80\x80\x80\x80/x", "\xF0\x80\x80\x80\x80/x" },           // past 4 bytes: no prefix
    };
    for (const auto& c : edge) {
        std::string option(c.in);
        stripCascadePrefix(option);
        check(option == c.out, "malformed or old option strips wrongly", c.in);
    }

    // cascadeOptionName: the option without its prefix in a prefixed menu, as it is in another one
    const char* const options[] = { "A/Arial", "\xC3\x89/\xC3\x89lan", "None" };
    const Menu menu = { options };
    check(cascadeOptionName(menu, 0, true) == "Arial", "prefixed option name", options[0]);
    check(cascadeOptionName(menu, 1, true) == "\xC3\x89lan", "prefixed option name", options[1]);
    check(cascadeOptionName(menu, 2, true) == "None", "prefixed option name", options[2]);
    check(cascadeOptionName(menu, 0, false) == "A/Arial", "plain option name", options[0]);

    if (failures == 0) {
        std::printf("ok   cascade_menu\n");
    }

    return failures == 0 ? 0 : 1;
}
