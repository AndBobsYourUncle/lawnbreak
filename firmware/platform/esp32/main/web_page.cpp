// The module's web page (firmware/web/index.html), embedded by the build (EMBED_TXTFILES, null-terminated).
extern const char index_html_start[] asm("_binary_index_html_start");
extern const char* kWebPage;
const char* kWebPage = index_html_start;
