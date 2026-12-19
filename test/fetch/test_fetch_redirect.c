// Copyright 2025 The Emscripten Authors.  All rights reserved.
// Emscripten is available under two separate licenses, the MIT license and the
// University of Illinois/NCSA Open Source License.  Both these licenses can be
// found in the LICENSE file.

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <emscripten/em_asm.h>
#include <emscripten/fetch.h>

// 301: Moved Permanently                      - https://developer.mozilla.org/en-US/docs/Web/HTTP/Status/301
// 302: Found (Previously "Moved Temporarily") - https://developer.mozilla.org/en-US/docs/Web/HTTP/Status/302
// 303: See Other                              - https://developer.mozilla.org/en-US/docs/Web/HTTP/Status/303
// 307: Temporary Redirect                     - https://developer.mozilla.org/en-US/docs/Web/HTTP/Status/307
// 308: Permanent Redirect                     - https://developer.mozilla.org/en-US/docs/Web/HTTP/Status/308
const int redirect_codes[] = {301, 302, 303, 307, 308};
const int num_codes = sizeof(redirect_codes) / sizeof(redirect_codes[0]);

void check_fetch_result(emscripten_fetch_t *fetch, int expected_status, const char *expected_url) {
  printf("Fetch finished with status %d\n", fetch->status);
  assert(fetch->status == expected_status);
  printf("Downloaded %llu bytes\n", fetch->numBytes);
  assert(strcmp(fetch->responseUrl, expected_url) == 0);
}

void fetchSyncTest(int code, const char *method) {
  char url[128];
  snprintf(url, sizeof(url), SERVER "/status/%d", code);
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  strcpy(attr.requestMethod, method);
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | EMSCRIPTEN_FETCH_SYNCHRONOUS | EMSCRIPTEN_FETCH_REPLACE;
  emscripten_fetch_t *fetch = emscripten_fetch(&attr, url);
  assert(fetch);
  check_fetch_result(fetch, 200, SERVER "/status/200");
  emscripten_fetch_close(fetch);
}

void onsuccess(emscripten_fetch_t *fetch);
void onreadystatechange(emscripten_fetch_t *fetch);

// State for async test
int async_code_idx = 0;
int async_method_idx = 0;
const char *methods[] = {"GET", "POST"};
const int num_methods = 2;

void start_next_async_fetch();

void onsuccess(emscripten_fetch_t *fetch) {
  check_fetch_result(fetch, 200, SERVER "/status/200");
  emscripten_fetch_close(fetch);
  start_next_async_fetch();
}

void onreadystatechange(emscripten_fetch_t *fetch) {
  printf("Fetch readyState %d responseUrl %s\n", fetch->readyState, fetch->responseUrl ? fetch->responseUrl : "is null");
  if (fetch->readyState < 2) {
    assert(NULL == fetch->responseUrl);
  } else {
    assert(0 == strcmp(fetch->responseUrl, SERVER "/status/200"));
  }
}

#ifdef TEST_REQUEST_OPTIONS
// Fetch request options, which need the Fetch backend.
typedef struct {
  const char *url;
  uint32_t attributes;
  bool withCredentials;
  const char *referrer;
  int status;
  // The expected response body, which for a /header/<name> URL is the value of
  // that request header, or the expected statusText of a failure.
  const char *expected;
} option_test;

#define HEADER SERVER "/header/"

const option_test option_tests[] = {
  {SERVER "/status/302", EMSCRIPTEN_FETCH_REDIRECT_ERROR},
  {HEADER "sec-fetch-mode", EMSCRIPTEN_FETCH_MODE_SAME_ORIGIN, .status = 200, .expected = "same-origin"},
  {HEADER "cache-control", EMSCRIPTEN_FETCH_CACHE_NO_STORE, .status = 200, .expected = "no-cache"},
  {HEADER "cache-control", EMSCRIPTEN_FETCH_CACHE_NO_CACHE, .status = 200, .expected = "max-age=0"},
#ifdef CROSS_ORIGIN_SERVER
  {SERVER "/status/302", EMSCRIPTEN_FETCH_REDIRECT_MANUAL, .expected = "opaqueredirect"},
  {CROSS_ORIGIN_SERVER "/header/sec-fetch-mode", EMSCRIPTEN_FETCH_MODE_NO_CORS, .expected = "opaque"},
  {HEADER "cookie", EMSCRIPTEN_FETCH_CREDENTIALS_SAME_ORIGIN, .status = 200, .expected = "fetch_options=1"},
  {HEADER "cookie", EMSCRIPTEN_FETCH_CREDENTIALS_OMIT, .withCredentials = true, .status = 200, .expected = ""},
  {HEADER "referer", EMSCRIPTEN_FETCH_REFERRER_POLICY_NO_REFERRER, .status = 200, .expected = ""},
  {HEADER "referer", EMSCRIPTEN_FETCH_REFERRER_POLICY_ORIGIN, .status = 200, .expected = SERVER "/"},
  {HEADER "referer", .referrer = SERVER "/referrer", .status = 200, .expected = SERVER "/referrer"},
#else
  // Outside of browsers the redirect response is not hidden.
  {SERVER "/status/302", EMSCRIPTEN_FETCH_REDIRECT_MANUAL, .status = 302},
#endif
};
int option_idx = 0;

void start_next_option_fetch();

void on_option_done(emscripten_fetch_t *fetch) {
  const option_test *t = &option_tests[option_idx++];
  char *body = strndup(fetch->data ? fetch->data : "", fetch->numBytes);
  printf("%s: status %d statusText '%s' body '%s'\n", fetch->url, fetch->status, fetch->statusText, body);
  assert(fetch->status == t->status);
  if (t->expected) assert(strcmp(fetch->status == 200 ? body : fetch->statusText, t->expected) == 0);
  free(body);
  emscripten_fetch_close(fetch);
  start_next_option_fetch();
}

void start_next_option_fetch() {
  if (option_idx == sizeof(option_tests) / sizeof(option_tests[0])) {
    printf("done\n");
    exit(0);
  }
  const option_test *t = &option_tests[option_idx];
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | t->attributes;
  attr.withCredentials = t->withCredentials;
  attr.referrer = t->referrer;
  attr.onsuccess = on_option_done;
  attr.onerror = on_option_done;
  emscripten_fetch_t *fetch = emscripten_fetch(&attr, t->url);
  assert(fetch);
}
#endif

void start_next_async_fetch() {
  if (async_code_idx >= num_codes) {
    async_code_idx = 0;
    async_method_idx++;
    if (async_method_idx >= num_methods) {
      // All async tests done, now run sync tests
#ifndef SKIP_SYNC_FETCH_TESTS
      for (int m = 0; m < num_methods; ++m) {
        for (int i = 0; i < num_codes; ++i) {
          fetchSyncTest(redirect_codes[i], methods[m]);
        }
      }
#endif
#ifdef TEST_REQUEST_OPTIONS
      start_next_option_fetch();
      return;
#else
      exit(0);
#endif
    }
  }
  int code = redirect_codes[async_code_idx++];
  const char *method = methods[async_method_idx];
  char url[128];
  snprintf(url, sizeof(url), SERVER "/status/%d", code);
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  strcpy(attr.requestMethod, method);
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
  attr.onsuccess = onsuccess;
  attr.onreadystatechange = onreadystatechange;
  emscripten_fetch_t *fetch = emscripten_fetch(&attr, url);
  assert(fetch);
}

int main() {
#ifdef CROSS_ORIGIN_SERVER
  MAIN_THREAD_EM_ASM(document.cookie = 'fetch_options=1; path=/header/cookie');
#endif
  start_next_async_fetch();
  return 99;
}
