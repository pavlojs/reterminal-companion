// Host-side unit tests for spend.cpp: reading OpenRouter's replies, and how
// an amount reads. The replies follow OpenRouter's API reference.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "spend.h"

static int passed = 0, failed = 0;

#define CHECK(expr)                                                       \
  do {                                                                    \
    if (expr) {                                                           \
      passed++;                                                           \
    } else {                                                              \
      failed++;                                                           \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
    }                                                                     \
  } while (0)

static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

static bool amountIs(double usd, const char *want) {
  char out[16];
  spendAmount(usd, out, sizeof out);
  if (strcmp(out, want)) fprintf(stderr, "  %g reads \"%s\", not \"%s\"\n", usd, out, want);
  return !strcmp(out, want);
}

// GET /api/v1/key: a key with a monthly limit of its own under a larger
// workspace budget. Every budget layer is listed under "budgets", before
// "effective_budget", the one that stops the key first: the numbers must
// come from that one. The label carries quotes, braces and brackets.
static const char *KEY_REPLY = R"({
  "data": {
    "allowed_data_regions": [],
    "budgets": [
      {"budget_id": "b1", "guardrail_id": null, "include_byok": false, "limit_usd": 50, "remaining_usd": 38,
       "reset_interval": "weekly", "resets_at": "2026-12-21T00:00:00.000Z", "scope": "workspace", "spend_usd": 12},
      {"budget_id": null, "guardrail_id": null, "include_byok": false, "limit_usd": 2, "remaining_usd": 1.59,
       "reset_interval": "monthly", "resets_at": "2027-01-01T00:00:00.000Z", "scope": "key_limit", "spend_usd": 0.41}
    ],
    "byok_usage": 0, "byok_usage_daily": 0, "byok_usage_monthly": 0, "byok_usage_weekly": 0,
    "creator_user_id": "user_1",
    "effective_budget": {"budget_id": null, "guardrail_id": null, "include_byok": false, "limit_usd": 2,
                         "remaining_usd": 1.59, "reset_interval": "monthly", "resets_at": "2027-01-01T00:00:00.000Z",
                         "scope": "key_limit", "spend_usd": 0.41},
    "expires_at": null,
    "free_model_daily_requests": {"limit": 1000, "remaining": 1000, "used": 0},
    "include_byok_in_limit": false, "is_free_tier": false, "is_management_key": false, "is_provisioning_key": false,
    "label": "sk-or-v1-0e6...1c96 \"board\" {notes} [voice]",
    "limit": 2, "limit_remaining": 1.59, "limit_reset": "monthly",
    "organization_id": null,
    "rate_limit": {"interval": "1h", "note": "This field is deprecated and safe to ignore.", "requests": -1},
    "usage": 3.5, "usage_daily": 0.0123, "usage_monthly": 0.41, "usage_weekly": 0.2,
    "workspace_id": "ws_1"
  }
})";

static void key() {
  Spend s = {};
  CHECK(spendReadKey(KEY_REPLY, s));
  CHECK(near(s.day, 0.0123));
  CHECK(near(s.month, 0.41));
  CHECK(s.budget);
  CHECK(near(s.limit, 2));
  CHECK(near(s.spent, 0.41));
  CHECK(near(s.left, 1.59));
  CHECK(!strcmp(s.every, "monthly"));
  CHECK(s.resets == 1798761600);  // 2027-01-01 00:00 UTC
  CHECK(!s.account && !s.balanceKnown);  // only /keys and /credits set these

  // Nothing limits the key: no budget, whatever "budgets" holds.
  Spend free = {};
  CHECK(spendReadKey(R"({"data":{"budgets":[{"limit_usd":9,"spend_usd":1,"remaining_usd":8,"reset_interval":"daily",)"
                     R"("resets_at":"2026-12-15T00:00:00.000Z","scope":"workspace"}],"effective_budget":null,)"
                     R"("limit":null,"limit_remaining":null,"usage_daily":0,"usage_monthly":1e-05}})",
                     free));
  CHECK(!free.budget);
  CHECK(near(free.month, 0.00001));
  CHECK(free.resets == 0 && free.every[0] == 0);

  // A limit that never starts again, already spent: nothing left.
  Spend spent = {};
  CHECK(spendReadKey(R"({"data":{"usage_daily":0.5,"usage_monthly":5.02,"effective_budget":{"limit_usd":5,)"
                     R"("spend_usd":5.02,"remaining_usd":-0.02,"reset_interval":null,"resets_at":null}}})",
                     spent));
  CHECK(spent.budget && near(spent.left, -0.02));
  CHECK(spent.every[0] == 0 && spent.resets == 0);

  // remaining_usd missing: what the limit and the spend leave.
  Spend left = {};
  CHECK(spendReadKey(R"({"data":{"usage_daily":0,"usage_monthly":0,"effective_budget":{"limit_usd":3,"spend_usd":1}}})", left));
  CHECK(left.budget && near(left.left, 2));

  // Not the key's numbers: an error, the wrong shape, cut off.
  Spend no = {};
  CHECK(!spendReadKey(R"({"error":{"message":"No auth credentials found","code":401}})", no));
  CHECK(!spendReadKey(R"({"data":{"usage_daily":"0.1","usage_monthly":0.2}})", no));
  CHECK(!spendReadKey(R"({"data":{"usage_daily":0.1}})", no));
  CHECK(!spendReadKey(R"({"data":{"usage_daily":0.1,"usage_mon)", no));
  CHECK(!spendReadKey("", no));
  CHECK(!spendReadKey("<html>Bad gateway</html>", no));
}

// GET /api/v1/keys: the account's keys, a page at a time, added up.
static void keys() {
  Spend s = {};
  CHECK(spendAddKeys(R"({"data":[
    {"hash":"a1","label":"sk-or-v1-111...aaa","name":"board","disabled":false,"limit":2,"usage":3.5,
     "usage_daily":0.0123,"usage_monthly":0.41,"usage_weekly":0.2,"tags":["home"]},
    {"hash":"b2","label":"sk-or-v1-222...bbb","name":"n8n \"flows\" [prod]","disabled":true,"limit":null,"usage":40,
     "usage_daily":0.5,"usage_monthly":2.5,"usage_weekly":1},
    {"hash":"c3","name":"old","usage":1,"usage_daily":0,"usage_monthly":0.5}
  ]})", s) == 3);
  CHECK(s.keys == 3);
  CHECK(near(s.accountDay, 0.5123));
  CHECK(near(s.accountMonth, 3.41));
  // A second page adds on; an empty one says there are no more.
  CHECK(spendAddKeys(R"({"data":[{"usage_daily":0.1,"usage_monthly":1}]})", s) == 1);
  CHECK(s.keys == 4 && near(s.accountDay, 0.6123) && near(s.accountMonth, 4.41));
  CHECK(spendAddKeys(R"({"data":[]})", s) == 0);
  CHECK(spendAddKeys("{ \"data\" : [ ] }", s) == 0);
  CHECK(s.keys == 4);
  // Not a list of keys.
  Spend no = {};
  CHECK(spendAddKeys(R"({"error":{"message":"Management key required","code":403}})", no) == -1);
  CHECK(spendAddKeys(R"({"data":{"usage_daily":1}})", no) == -1);
  CHECK(spendAddKeys(R"({"data":[{"usage_daily":1,"usage_monthly":2},{"usage_daily":)", no) == -1);
  CHECK(spendAddKeys("", no) == -1);
}

// GET /api/v1/credits: what was bought, less what was used.
static void credits() {
  Spend s = {};
  CHECK(spendReadCredits(R"({"data":{"total_credits":20,"total_usage":3.41}})", s));
  CHECK(s.balanceKnown && near(s.balance, 16.59));
  Spend no = {};
  CHECK(!spendReadCredits(R"({"error":{"message":"Forbidden","code":403}})", no));
  CHECK(!spendReadCredits(R"({"data":{"total_credits":20}})", no));
  CHECK(!no.balanceKnown);
}

static void amounts() {
  CHECK(amountIs(0, "0.00"));
  CHECK(amountIs(-0.02, "0.00"));  // a limit overspent: nothing left
  CHECK(amountIs(NAN, "0.00"));
  CHECK(amountIs(0.00001, "<0.001"));
  CHECK(amountIs(0.0009, "<0.001"));
  CHECK(amountIs(0.001, "0.001"));
  CHECK(amountIs(0.0123, "0.012"));
  CHECK(amountIs(0.0994, "0.099"));
  CHECK(amountIs(0.09996, "0.10"));  // never "0.100"
  CHECK(amountIs(0.41, "0.41"));
  CHECK(amountIs(1.59, "1.59"));
  CHECK(amountIs(12.3, "12.30"));
  CHECK(amountIs(1234.5, "1234.50"));
}

static void times() {
  CHECK(spendIsoTime("2027-01-01T00:00:00.000Z") == 1798761600);
  CHECK(spendIsoTime("2026-10-12T00:00:00.000Z") == 1791763200);  // the API reference's example
  CHECK(spendIsoTime("2028-02-29T12:00:00Z") == 1835438400);      // a leap day
  CHECK(spendIsoTime("1970-01-01T00:00:00Z") == 0);
  CHECK(spendIsoTime(nullptr) == 0);
  CHECK(spendIsoTime("") == 0);
  CHECK(spendIsoTime("monthly") == 0);
  CHECK(spendIsoTime("2027-13-01T00:00:00Z") == 0);
  CHECK(spendIsoTime("2027-01-01") == 0);
}

int main() {
  key();
  keys();
  credits();
  amounts();
  times();
  printf("spend: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
