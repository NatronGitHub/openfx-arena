/*
####################################################################
#
# Copyright (C) 2019 Ole-André Rodlie <ole.andre.rodlie@gmail.com>
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU Lesser General Public
# License as published by the Free Software Foundation; either
# version 2.1 of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
# Lesser General Public License for more details.
#
####################################################################
*/

#include <string>
#include <vector>

#include <pango/pangocairo.h>
#include <pango/pangofc-fontmap.h>
#include <fontconfig/fontconfig.h>

class RichText
{
public:
    enum RichTextAlignment
    {
        RichTextAlignLeft,
        RichTextAlignRight,
        RichTextAlignCenter
    };
    enum RichTextWrap
    {
        RichTextWrapNone,
        RichTextWrapWord,
        RichTextWrapChar,
        RichTextWrapWordChar
    };
    struct RichTextRenderResult
    {
        bool success;
        unsigned char* buffer;
        int sW; // cairo surface width
        int sH; // cairo surface height
        int pW; // pango layout width
        int pH; // pango layout height
    };
    struct RichTextSubtitle
    {
        double start;
        double end;
        std::string str;
    };

    /** @brief extract string from start to end */
    static const std::string extract(const std::string &str,
                                     const std::string &start,
                                     const std::string &end);

    /** @brief compare strings */
    static bool compare(const std::string & l,
                        const std::string & r);

    /** @brief replace from to in string */
    static bool replace(std::string& str,
                        const std::string& from,
                        const std::string& to);

    /** @brief trim string */
    static const std::string trimmed(const std::string &str,
                                     bool whitespace = true,
                                     bool singlequote = true,
                                     bool doublequote = true);

    /** @brief does string contain what? */
    static bool contains(const std::string &str,
                         const std::string &what);

    /** @brief does string start with what? */
    static bool startsWith(const std::string &str,
                           const std::string &what);

    /** @brief convert string (HH:MM:SS,MS) to double */
    static double strTimeToSecs(const std::string &str);

    /** @brief is string html? */
    static bool isHtml(const std::string &str);

    /** @brief is string "rich text" html? */
    static bool isRichText(const std::string &str,
                           bool strictMode = true);

    /** @brief is string legacy Natron "rich text" html? */
    static bool isNatronLegacyRichText(const std::string &str);

    /** @brief convert html to pango markup */
    static const std::string convertHtmlToMarkup(const std::string &str,
                                                 double renderScale = 0.0);

    /** @brief set pango layout text align */
    static void setLayoutAlign(PangoLayout *layout,
                               int align = RichTextAlignLeft);

    /** @brief set pango layout word wrap */
    static void setLayoutWrap(PangoLayout *layout,
                              int wrap = RichTextWrapWord);

    /** @brief set pango layout text justify */
    static void setLayoutJustify(PangoLayout *layout,
                                 bool justify = true);

    /** @brief set pango layout markup */
    static void setLayoutMarkup(PangoLayout *layout,
                                const std::string &str,
                                double renderScale = 0.0);

    /** @brief set pango layout width */
    static void setLayoutWidth(PangoLayout *layout,
                               int width);

    /** @brief a new layout for cr, on a FreeType+fontconfig fontmap of its own that uses fc (not
        the thread's default fontmap, which lives as long as the thread and which the thread's
        other users share); release it with g_object_unref() */
    static PangoLayout* createLayout(cairo_t *cr,
                                     FcConfig *fc);

    /** @brief render rich text to buffer */
    static RichTextRenderResult renderRichText(int width,
                                               int height,
                                               FcConfig *fc,
                                               const std::string &html,
                                               int wrap,
                                               int align,
                                               int justify,
                                               double rX,
                                               double rY,
                                               bool flip = false,
                                               bool noBuffer = false);

    /** @brief parse SRT subtitle file */
    static std::vector<RichTextSubtitle> parseSRT(const std::string &filename);

    /** @brief read text from file */
    static std::string readTextFile(const std::string &txt);
};
