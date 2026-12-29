#pragma once

const char* launcher_i18n_language(void);
const char* launcher_i18n_text(const char* english);
// A static string; null goes back to the language this build was made for.
void launcher_i18n_set_language(const char* language);
