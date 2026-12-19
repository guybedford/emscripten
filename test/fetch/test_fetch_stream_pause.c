// Copyright 2026 The Emscripten Authors.  All rights reserved.
// Emscripten is available under two separate licenses, the MIT license and the
// University of Illinois/NCSA Open Source License.  Both these licenses can be
// found in the LICENSE file.

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <emscripten/emscripten.h>
#include <emscripten/eventloop.h>
#include <emscripten/fetch.h>

// The rest of the body arrives well within this time, so a pause that did not
// hold back delivery would be caught by the callbacks.
#define PAUSE_MSECS 300

#ifndef ATTRIBUTES
#define ATTRIBUTES EMSCRIPTEN_FETCH_STREAM_DATA
#endif

#ifdef MOCK
// Served by test_fetch_stream_pause_pre.js.
#define URL "mock.dat"
#define TOTAL (20 * 1024 * 1024 + 4 * 65536)
#else
#define URL "pause.dat"
#define TOTAL (4 * 1024 * 1024)
#endif

bool paused;
bool finished;
int pauses;
uint64_t received;
const char* pausedData;

EMSCRIPTEN_KEEPALIVE bool isPaused(void) {
  return paused;
}

// Byte i of the body is (i >> 12) & 0xff.
void checkData(emscripten_fetch_t* fetch) {
  for (uint64_t i = 0; i < fetch->numBytes; i++) {
    assert((unsigned char)fetch->data[i] == (((fetch->dataOffset + i) >> 12) & 0xff));
  }
}

void resume(void* arg) {
  emscripten_fetch_t* fetch = arg;
#ifdef CLOSE_PAUSED
  emscripten_fetch_close(fetch);
#else
  if (pausedData) {
    // The last chunk delivered is still in place.
    assert(fetch->data == pausedData);
    checkData(fetch);
  }
  paused = false;
  uint64_t before = received;
  assert(emscripten_fetch_resume(fetch) == EMSCRIPTEN_RESULT_SUCCESS);
  assert(emscripten_fetch_resume(fetch) == EMSCRIPTEN_RESULT_SUCCESS);
  assert(received == before);
#endif
}

void pause(void* arg) {
  emscripten_fetch_t* fetch = arg;
  if (paused || finished) {
    return;
  }
  assert(emscripten_fetch_pause(fetch) == EMSCRIPTEN_RESULT_SUCCESS);
  assert(emscripten_fetch_pause(fetch) == EMSCRIPTEN_RESULT_SUCCESS);
  paused = true;
#ifndef TIMEOUT_PAUSED
  emscripten_set_timeout(resume, pauses++ ? 0 : PAUSE_MSECS, fetch);
#endif
}

void onreadystatechange(emscripten_fetch_t* fetch) {
#ifdef PAUSE_AT_HEADERS
  if (fetch->readyState == 2) {
    pause(fetch);
  }
#endif
}

void onprogress(emscripten_fetch_t* fetch) {
#ifndef UNSUPPORTED
  assert(!paused);
  assert(fetch->numBytes > 0);
  assert(fetch->dataOffset == received);
  checkData(fetch);
  received += fetch->numBytes;
  pausedData = fetch->data;
#ifdef PAUSE_FROM_TIMER
  // Pauses while the next chunk is already being read.
  emscripten_set_timeout(pause, 0, fetch);
#else
  // Pausing in every onprogress delivers one chunk for each resume.
  pause(fetch);
#endif
#endif
}

void onsuccess(emscripten_fetch_t* fetch) {
#if defined(CLOSE_PAUSED) || defined(TIMEOUT_PAUSED)
  assert(false);
#elif !defined(UNSUPPORTED)
  assert(!paused);
  assert(received == TOTAL);
#endif
  finished = true;
  emscripten_fetch_close(fetch);
  printf("done\n");
}

void onerror(emscripten_fetch_t* fetch) {
  assert(paused);
#if defined(CLOSE_PAUSED)
  assert(fetch->status == (unsigned short)-1);
#elif defined(TIMEOUT_PAUSED)
  // A finished fetch has nothing left to pause.
  assert(emscripten_fetch_resume(fetch) == EMSCRIPTEN_RESULT_SUCCESS);
  emscripten_fetch_close(fetch);
#else
  assert(false);
#endif
  printf("done\n");
}

int main() {
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  strcpy(attr.requestMethod, "GET");
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | EMSCRIPTEN_FETCH_REPLACE | ATTRIBUTES;
  attr.onsuccess = onsuccess;
  attr.onprogress = onprogress;
  attr.onerror = onerror;
  attr.onreadystatechange = onreadystatechange;
#ifdef TIMEOUT_PAUSED
  attr.timeoutMSecs = 1000;
#else
  attr.timeoutMSecs = 2*60*1000;
#endif
  emscripten_fetch_t* fetch = emscripten_fetch(&attr, URL);
#ifdef UNSUPPORTED
  assert(emscripten_fetch_pause(fetch) == EMSCRIPTEN_RESULT_NOT_SUPPORTED);
  assert(emscripten_fetch_resume(fetch) == EMSCRIPTEN_RESULT_NOT_SUPPORTED);
#endif
  return 0;
}
