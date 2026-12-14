// Notes and to-dos, kept in the board's flash, changed by voice: hold the top
// button, speak, and the AI turns what it heard into tasks and notes.
#pragma once
#include <Arduino.h>
#include <vector>

#include "spend.h"

struct NoteItem {
  bool task, done;
  String text;
  uint32_t added;  // unix seconds; 0 for items saved before this was kept
  uint8_t mark = 0;  // NOTE_NEW / NOTE_CHANGED: the last AI answer did this (RAM only, never saved)
};
enum : uint8_t { NOTE_NEW = 1, NOTE_CHANGED = 2 };

void notesBegin();                    // loads the saved list
std::vector<NoteItem> &notesItems();
void notesDemo(bool on);  // screenshots: show made-up items (never saved) instead of the real ones  // tasks and notes in the order they were added
void notesToggle(int index);          // tick or untick a task; saved at once
void notesSetTask(int index, bool task);  // a note becomes a task, or the other way; saved
void notesDelete(int index);          // saved at once
// The page in a browser (web.h): the list's generation, which changes with
// every change, so a page made from an older list asks again instead of
// changing the wrong item; a text changed; an item added at the end (false
// when the list is full). Saved at once.
uint32_t notesGen();
void notesSetText(int index, const String &text);
bool notesAdd(bool task, const String &text);

// What the last answer added (NOTE_NEW) or ticked (NOTE_CHANGED) stays
// marked on screen for a while: the Notes screen clears the marks when the
// person leaves it or after notesMarkedAt() is two minutes old. RAM only.
bool notesMarked();        // some item is marked
uint32_t notesMarkedAt();  // millis() of the answer that marked them
void notesClearMarks();
// Testing (the serial "note ai" command): `out` applied as if the AI had
// answered it ("TASK: ...", "NOTE: ...", "DONE: 2", "SAY: ..." lines) about
// the list as it is now. `say` is its SAY line.
void notesApplyAi(const String &out, String &say);

// Records from the microphone while keepGoing() is true (30 s at most).
// The caller frees *pcm. Returns the number of samples, 16 kHz mono; 0 and
// micError() says why when it couldn't record.
size_t micRecord(bool (*keepGoing)(), int16_t **pcm);
const char *micError();

// An OpenAI key is set (openai.api_key): voice notes, dictation and the AI
// sorting work. Without one, typed notes are sorted by how they start.
bool notesAiConfigured();

// AI spend, on the network task: what the key has spent (OpenRouter's GET
// /v1/key) and, with openai.read_key, the whole account. Needs the key and
// openai.base_url. False, and why in `error`, when the key's numbers didn't
// come; true with an `error` when only the account's didn't.
bool notesSpendConfigured();
bool notesFetchSpend(Spend &s, String &error);

// The network part of a voice note, a typed note or dictation runs on its
// own task (its stack in PSRAM), so the screen, the buttons, the timer and
// the USB setup keep going while OpenAI or the relay answers. Every wait is
// bounded (connect 5 s, TLS handshake 8 s, an answer 25 s), and Cancel
// stops waiting at once (the answer, if one comes, is dropped).
enum NotesJob : uint8_t {
  JOB_NOTE,     // speech: to text, then to the AI with the list
  JOB_TYPED,    // typed words: to the AI with the list
  JOB_DICTATE,  // speech to text only (the keyboard's microphone)
  JOB_RECIPE_VOICE,  // Recipes: speech to text, then the AI writes a recipe (recipes.h)
  JOB_RECIPE_TYPED,  // Recipes: typed words to the AI
  JOB_GAME,          // a game (games.h): its words to the AI, with its own instructions and JSON schema
  JOB_BRIEF,         // the brief (briefapp.ino): what the board knows about the day, to the AI for its sentence
};
static inline bool notesJobIsRecipe(NotesJob k) { return k == JOB_RECIPE_VOICE || k == JOB_RECIPE_TYPED; }
void notesWorkerBegin();  // in setup(), once: the task that does the network part
// Starts one. `pcm` (from micRecord) is handed over: the job frees it.
// False, and `why` for the screen, when the last one is still finishing.
// `queued`: the recording's copy on the card (notesQueueSave), settled when the job ends.
bool notesStart(NotesJob kind, int16_t *pcm, size_t samples, const String &typed, String &why, const String &queued = String());

// Voice notes wait on the microSD card (.sticky/voice) when they can't be
// turned into text at once: saved before they're sent, removed once their
// words are kept, sent again when the network, the key or the credit is back.
bool notesQueueSave(const int16_t *pcm, size_t samples, String &path);  // the loop; false without a card, or when it can't be written
void notesQueueTick();  // the loop, every pass: the oldest waiting recording goes out when the AI is free and reachable
int notesQueued();      // recordings waiting on the card, as last counted (0 without a card)
// A game's request (Quiz, Adventure): the AI answers `input` under
// `instructions` as strict JSON (`schema`, called `name`), waiting `waitMs`
// at most. It comes back as a recipe does: `say` is why it failed ("" when
// it worked), `raw` the AI's text, for the game's own parser on the loop.
bool notesStartGame(const char *name, const String &instructions, const String &schema, const String &input, uint32_t waitMs, String &why);
// The brief's sentence: `input` (briefAiInput()) to the AI, which answers in
// the board's language. notesStartBrief() runs it as a job, collected as a
// game's is (notesFinish(): `say` is why it failed, `raw` the sentence);
// notesAskBrief() asks at once on the caller's task (a silent wake, which
// has no job task): true with the sentence, or false and why.
bool notesStartBrief(const String &input, String &why);
bool notesAskBrief(const String &input, String &say, String &why);
NotesJob notesKind();  // the kind of the job on now (or the last one)
bool notesPending();  // a job is on and not cancelled: the screen says "Thinking..."
bool notesBusy();     // the network part is still running (perhaps a cancelled one)
// The loop calls this often: once the job is done it is applied here (the
// list is changed and saved on the loop, never on the job's task) and it
// returns true, with `say` for the screen and, for dictation, `heard`. A
// recipe job changes no list: `say` is why it failed ("" when it worked),
// `heard` what was asked, and `raw` the AI's text for recipeParse().
bool notesFinish(String &say, String &heard, NotesJob &kind, String *raw = nullptr);
void notesCancel();
uint32_t notesStackFree();

// Testing only (the serial "airelay" command): until the next restart, send
// the AI's requests to https://host:port, without checking its certificate
// and without the OpenAI key, so a fake server on a computer can answer. "" ends it.
void notesTestRelay(const String &host, int port);  // the job task's stack never used so far, in bytes
