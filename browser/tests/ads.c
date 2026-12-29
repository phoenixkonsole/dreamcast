/* Test of browser/dc/ads_dc.c on the PC, see ads.sh. (c) 2026 Pascal Papara, GPL v2 */
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include "dc_ui.h"
struct dc_settings dc_settings = { .ads = true };
bool dc_report;
void dc_ui_changed(void) {}
int main(void)
{
	const char *page = "https://news.example.org/a";
	static const struct { const char *url; bool refuse; } t[] = {
		{ "https://doubleclick.net/x.js", true }, { "https://ad.DoubleClick.net:443/x?a=1", true },
		{ "https://notdoubleclick.net/", false }, { "https://www.google-analytics.com/analytics.js", true },
		{ "https://pagead2.googlesyndication.com/pagead/js/adsbygoogle.js", true },
		{ "https://en.wikipedia.org/wiki/Advertising", false }, { "https://upload.wikimedia.org/a/ads.png", false },
		{ "https://www.youtube.com/", false }, { "https://i.ytimg.com/vi/a/default.jpg", false },
		{ "https://code.jquery.com/jquery-3.7.1.min.js", false }, { "https://html.duckduckgo.com/html/?q=ads", false },
		{ "file:///cd/res/doubleclick.net", false }, { "data:image/png,doubleclick.net", false }, { "http://com/", false },
		{ "https://github.com/", false }, { "https://", false }, { "https://www.google.com/recaptcha/api.js", false },
	};
	dc_ads_load();
	for (unsigned i = 0; i < sizeof(t) / sizeof(*t); i++)
		if (dc_ads_refuse(t[i].url, page) != t[i].refuse) { printf("wrong: %s\n", t[i].url); return 1; }
	assert(!dc_ads_refuse("https://static.doubleclick.net/a.png", "https://www.doubleclick.net/"));
	assert(dc_ads_refuse("https://static.doubleclick.net/a.png", NULL));
	assert(dc_ads_count(true) == 5 && dc_ads_count(false) == 0);
	dc_settings.ads = false;
	assert(!dc_ads_refuse("https://doubleclick.net/x.js", page));
	puts("ads: pass");
	return 0;
}
