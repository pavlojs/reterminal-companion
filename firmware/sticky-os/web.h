// The page in a browser (Settings > Page in a browser): the notes, to tick,
// change, delete, add and take away as Markdown, and the books on the card,
// to send from a computer and delete. It runs only while its Settings page is
// on screen: that page shows the address and a 6-digit code made for the
// time it's open. A browser gives the code once and gets a cookie that ends
// with the page. Plain HTTP, on the network the board is on.
#pragma once
#include <Arduino.h>

bool webStart(const String &boardName);  // starts serving (needs WiFi); false when it couldn't
void webStop();
bool webRunning();
String webCode();     // "482 913"
String webMdnsHost(); // "sticky-1a2b.local", "" when mDNS didn't start
uint32_t webLastHit();  // millis() of the last request
// The loop, every pass while it runs: answers what came. True when the
// screen should be drawn again (five wrong codes made a new one).
bool webTick();
