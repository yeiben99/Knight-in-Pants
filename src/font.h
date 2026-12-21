#pragma once
#include "core.h"
#include <string>
#include <vector>

// The font and the pad are both indexed 256 x 256 mobile BMPs.
std::vector<U> readBitmap256(const char *path);
std::wstring decodeText(const std::string &text);
int textWidth(const std::string &text, int size);
void drawTextCentered(const std::string &text, float cx, float cy, int size, U tint, bool orange,
                      int maxWidth, bool dropShadow = true);
