#!/usr/bin/env node
// T3 Pet bridge: a small HTTP server on your Mac that lets the ESP32 pet talk to T3 Code.
// It uses T3 Code's own `t3` command for chats and its /api/voice API for speech-to-text.
// No dependencies; needs Node 18+.
import { createServer } from 'node:http';
import { createInterface } from 'node:readline';
import { spawn, execFileSync } from 'node:child_process';
import { randomBytes, timingSafeEqual, createHash } from 'node:crypto';
import { readFileSync, writeFileSync, mkdirSync, mkdtempSync, rmSync, existsSync, realpathSync, statSync, renameSync } from 'node:fs';
import { homedir, networkInterfaces, tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { watchSessions } from './sessions.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const CONFIG_FILE = process.env.PET_CONFIG || join(HERE, 'config.json');
const HEADER_FILE = process.env.PET_HEADER || join(HERE, '..', 'firmware', 'main', 'pet_config.h');
const DEFAULT_PROJECT = resolve(HERE, '..', '..', 'pet-home');

const MAX_AUDIO_BYTES = 16000 * 2 * 30; // 30 s of 16 kHz mono PCM16
const MAX_SPEECH_BYTES = 16000 * 2 * 60; // Pablo speaks at most a minute
const DEFAULT_MODEL = 'claude-haiku-5-5'; // quick answers for short chats
// What the pet's "Brain" setting can choose. Only new chats take it.
const BRAINS = { haiku: DEFAULT_MODEL, sonnet: 'claude-sonnet-5-6', opus: 'claude-opus-5-6' };
const PAGE = 8; // chats sent to the pet at a time
const SAY_BIN = process.env.SAY_BIN || '/usr/bin/say';
const VOICE_DIR = process.env.PET_VOICE_DIR || resolve(HERE, '..', '..', 'tools', 'voice');
const GEORGE = 'George'; // Kokoro's British male voice, the default once installed
const GEORGE_TIMEOUT_MS = 25_000; // the board gives up after 30 s
const MAX_TEXT_CHARS = 1000;
const MAX_REPLY_CHARS = 1800;
const FIRST_MESSAGE_HINT =
  '(You are chatting through a tiny round screen. Reply in plain English text, ' +
  'under 60 words, without markdown.)\n\n';
const GREETING = 'Pablo here. What do you need?';

// ---------- config ----------

function loadConfig() {
  const saved = existsSync(CONFIG_FILE) ? JSON.parse(readFileSync(CONFIG_FILE, 'utf8')) : {};
  return {
    port: 8737,
    project: DEFAULT_PROJECT,
    threadId: null,
    provider: null, // e.g. "claudeAgent"; a new chat needs both provider and model
    model: null,
    ...saved,
    token: saved.token || randomBytes(16).toString('hex'),
  };
}

function writeConfig(data) {
  mkdirSync(dirname(CONFIG_FILE), { recursive: true });
  writeFileSync(CONFIG_FILE, JSON.stringify(data, null, 2) + '\n', { mode: 0o600 });
}

/** The voice in the file, which the "voice" command may change while the bridge runs. */
function savedVoice() {
  try {
    return JSON.parse(readFileSync(CONFIG_FILE, 'utf8')).voice;
  } catch {
    return undefined;
  }
}

function saveConfig(config) {
  writeConfig({ ...config, voice: savedVoice() ?? config.voice });
}

// ---------- the t3 command ----------

const T3_BIN =
  process.env.T3_BIN ||
  [join(homedir(), '.local/bin/t3'), join(homedir(), '.t3/bin/t3')].find(existsSync) ||
  't3';

/** Run `t3 …`, feeding `input` on stdin. Resolves even when the command fails. */
function t3(args, input = '') {
  return new Promise((done) => {
    const child = spawn(T3_BIN, args, { stdio: ['pipe', 'pipe', 'pipe'] });
    let out = '';
    let err = '';
    child.stdout.on('data', (d) => (out += d));
    child.stderr.on('data', (d) => (err += d));
    child.on('error', (e) => done({ code: 127, out, err: e.message }));
    child.on('close', (code) => done({ code, out, err }));
    child.stdin.on('error', () => {});
    child.stdin.end(input);
  });
}

function parseJson(text) {
  const start = text.search(/[[{]/);
  if (start < 0) return null;
  try {
    return JSON.parse(text.slice(start));
  } catch {
    return null;
  }
}

function t3Error(result) {
  const text = `${result.err}\n${result.out}`;
  if (/No running T3 Code server/i.test(text)) return 'T3 Code is not running on your Mac.';
  if (/No T3 Code project matches/i.test(text)) return 'Pablo\'s project is not added in T3 Code.';
  const line = text.split('\n').map((l) => l.trim()).filter(Boolean)[0];
  return line ? line.slice(0, 200) : `t3 failed (exit ${result.code}).`;
}

// ---------- text for a small screen ----------

// Session titles may be in Russian, which the pet's font cannot draw: spell them in Latin letters.
const CYRILLIC = 'а:a б:b в:v г:g д:d е:e ё:e ж:zh з:z и:i й:y к:k л:l м:m н:n о:o п:p р:r с:s т:t у:u ф:f х:kh ц:ts ч:ch ш:sh щ:sch ъ: ы:y ь: э:e ю:yu я:ya';
const LATIN = new Map(CYRILLIC.split(' ').map((pair) => pair.split(':')));
const latin = (text) =>
  text.replace(/[\u0400-\u04ff]/g, (c) => {
    const found = LATIN.get(c.toLowerCase());
    if (found === undefined) return c;
    return c === c.toLowerCase() ? found : found.charAt(0).toUpperCase() + found.slice(1);
  });

/** The pet's font only has plain ASCII, so tidy markdown and swap other characters. */
export function forScreen(text, limit = MAX_REPLY_CHARS) {
  const plain = latin(String(text ?? ''))
    .replace(/```[\w-]*\n?/g, '')
    .replace(/\[([^\]]*)\]\([^)]*\)/g, '$1')
    .replace(/^#{1,6}\s+/gm, '')
    .replace(/\*\*|__|`/g, '')
    .replace(/[\u2018\u2019]/g, "'")
    .replace(/[\u201c\u201d\u00ab\u00bb]/g, '"')
    .replace(/[\u2013\u2014\u2212]/g, '-')
    .replace(/\u2026/g, '...')
    .replace(/[\u2022\u00b7]/g, '*')
    .replace(/\u2192/g, '->')
    .replace(/\u00a0/g, ' ')
    .normalize('NFKD')
    .replace(/[\u0300-\u036f]/g, '')
    .replace(/[^\x20-\x7e\n]/gu, '?')
    .replace(/\n{3,}/g, '\n\n')
    .trim();
  return plain.length > limit ? plain.slice(0, limit - 3) + '...' : plain;
}

// ---------- what Pablo may do ----------
// Pablo may read. Writing files, shell commands and T3 Code's own tools wait for your OK in
// T3 Code. Two things enforce it: his project is "Supervised" in T3 Code, and the rules below
// sit in the project folder, because Supervised alone still lets some of these through.

const SUPERVISED = 'approval-required';
const ASK_RULES = ['Bash', 'Monitor', 'Edit', 'Write', 'NotebookEdit', 'mcp__t3-code'];
const APPROVALS = ['command', 'file-read', 'file-change', 'permission', 'mcp-elicitation'];
const NEED_OK = 'I need your OK for that. Approve or decline it in T3 Code on your Mac.';

const t3Home = () => process.env.T3CODE_HOME || join(homedir(), '.t3');
const rulesFile = () => join(config.project, '.claude', 'settings.json');
const t3SettingsFile = () => join(t3Home(), 'userdata', 'settings.json');

/** A settings file's contents; empty if there is none. A damaged one is an error, never replaced. */
function readSettings(file) {
  try {
    return JSON.parse(readFileSync(file, 'utf8'));
  } catch (error) {
    if (error.code === 'ENOENT') return {};
    throw new Error(`Could not read ${file}`);
  }
}

function writeSettings(file, data) {
  mkdirSync(dirname(file), { recursive: true });
  const mode = existsSync(file) ? statSync(file).mode & 0o777 : 0o600;
  writeFileSync(`${file}.tmp`, JSON.stringify(data, null, 2) + '\n', { mode });
  renameSync(`${file}.tmp`, file);
}

async function t3Get(path) {
  const response = await t3Fetch(path, { headers: { 'x-t3-orchestration-protocol': '2' } });
  if (!response.ok) throw new HttpError(502, `T3 Code did not answer (${response.status}).`);
  return response.json();
}

async function projectId() {
  const { projects } = await t3Get('/api/projects');
  return projects.find((p) => !p.deletedAt && p.workspaceRoot === config.project)?.id;
}

/** Whether the chat is stopped on something only you can allow (not an ordinary question). */
async function needsApproval(threadId) {
  const body = await t3Get(`/api/orchestration/threads/${threadId}`);
  const requests = (body.projection ?? body).runtimeRequests ?? [];
  return requests.some((r) => r.status === 'pending' && APPROVALS.includes(r.kind));
}

/** Refuse to send anything unless T3 Code will ask you before Pablo changes something. */
async function assertSupervised() {
  const rules = readSettings(rulesFile());
  if (rules.autoMemoryEnabled !== false || ASK_RULES.some((r) => !rules.permissions?.ask?.includes(r))) {
    throw new Error("Pablo's safety rules are missing. Run setup again.");
  }
  const id = await projectId();
  const mode = readSettings(t3SettingsFile()).projectSettingsOverrides?.[id]?.defaultRuntimeMode;
  if (!id || mode !== SUPERVISED) throw new Error("Pablo's project is not Supervised. Run setup again.");
  if (!config.threadId) return;
  const thread = (await allThreads()).find((t) => t.threadId === config.threadId);
  if (!thread) {
    config.threadId = null; // deleted in T3 Code: start a new one
    return;
  }
  if (thread.runtimeMode !== SUPERVISED) throw new Error('That chat has full access. Start a new chat.');
  if (thread.waitingForInput && (await needsApproval(thread.threadId))) {
    throw new Error('First approve or decline the last request in T3 Code.');
  }
}

// ---------- chat ----------

const config = loadConfig();
const chat = { seq: 1, state: 'idle', title: '', you: '', reply: '', voice: 'unknown' };

function update(patch) {
  Object.assign(chat, patch);
  chat.seq += 1;
}

let turn = 0; // goes up with each message or chat switch, ending any watch on the one before

async function sendMessage(text) {
  update({ state: 'thinking', you: forScreen(text, 300), reply: '' });
  await assertSupervised();
  turn += 1;
  const isNew = !config.threadId;
  const args = isNew
    ? ['thread', 'start', config.project, '-', '--title', 'Pablo chat', '--wait', '--json']
    : ['thread', 'send', config.threadId, '-', '--wait', '--json'];
  if (isNew && config.provider && config.model) {
    args.push('--provider', config.provider, '--model', config.model);
  }
  const result = await t3(args, isNew ? FIRST_MESSAGE_HINT + text : text);
  const data = parseJson(result.out);

  if (isNew && data?.threadId) {
    config.threadId = data.threadId;
    saveConfig(config);
    update({ title: 'Pablo chat' });
  }
  if (data?.status === 'completed') {
    update({ state: 'idle', reply: forScreen(data.reply || '(done, no text reply)') });
  } else if (data?.status === 'waiting' || result.code === 2) {
    if (await needsApproval(config.threadId)) {
      update({ state: 'idle', reply: NEED_OK });
      followApproval(config.threadId).catch((e) => console.error(`Watching the chat: ${e.message}`));
    } else {
      update({ state: 'waiting', reply: await latestAssistantText() });
    }
  } else if (data?.delivery === 'answered') {
    update({ state: 'idle', reply: 'Answer sent.' });
  } else {
    update({ state: 'error', reply: forScreen(data?.error || t3Error(result)) });
  }
}

const pause = (ms) => new Promise((done) => setTimeout(done, ms));

/** After "I need your OK": watch the chat, and bring the answer back once you have decided. */
async function followApproval(threadId) {
  const mine = turn;
  for (const end = Date.now() + 60 * 60_000; Date.now() < end; ) {
    await pause(3000);
    if (mine !== turn) return;
    const shown = await t3(['thread', 'show', threadId, '--messages', '1', '--json']);
    const thread = parseJson(shown.out)?.thread;
    if (!thread || mine !== turn) continue;
    if (thread.pendingRequestCount > 0) {
      if (chat.state === 'thinking') update({ state: 'idle', reply: NEED_OK });
      continue;
    }
    const over = ['completed', 'failed', 'cancelled', 'interrupted', 'idle'].includes(thread.status);
    if (chat.state !== 'thinking') {
      update({ state: 'thinking', reply: '' });
      // The pet announces a reply only if it saw him thinking, and it looks every 4 seconds.
      if (over) await pause(5000);
      if (mine !== turn) return;
    }
    if (over) {
      update({ state: 'idle', reply: await latestAssistantText('Done.') });
      return;
    }
  }
}

async function latestAssistantText(none = 'The agent has a question. Open T3 Code to see it.') {
  const result = await t3(['thread', 'show', config.threadId, '--messages', '4', '--json']);
  const messages = parseJson(result.out)?.messages ?? [];
  const last = messages.filter((m) => m.role === 'assistant').at(-1);
  return forScreen(last?.text || none);
}

/** How long ago, short enough for a list on a small screen. */
export function age(iso, now = Date.now()) {
  const minutes = Math.floor((now - Date.parse(iso)) / 60_000);
  if (!(minutes >= 1)) return 'now';
  if (minutes < 60) return `${minutes} m`;
  if (minutes < 48 * 60) return `${Math.floor(minutes / 60)} h`;
  return `${Math.floor(minutes / 1440)} d`;
}

async function allThreads() {
  const result = await t3(['thread', 'list', '--project', config.project, '--json']);
  const threads = parseJson(result.out);
  if (result.code !== 0 || !Array.isArray(threads)) throw new HttpError(502, t3Error(result));
  return threads;
}

const forPet = (t) => ({
  id: t.threadId,
  title: forScreen(t.title, 40),
  age: age(t.updatedAt),
  current: t.threadId === config.threadId,
});

/** One page of chats, newest first; the pet asks for more as you scroll. */
async function listThreads(offset = 0) {
  const threads = await allThreads();
  return { threads: threads.slice(offset, offset + PAGE).map(forPet), more: threads.length > offset + PAGE };
}

async function selectThread(id) {
  if (chat.state === 'thinking') throw new HttpError(409, 'Wait for the reply first.');
  if (!id) {
    turn += 1;
    config.threadId = null;
    saveConfig(config);
    // Thinking for a moment first, so the pet takes the greeting as new and says it aloud.
    update({ state: 'thinking', title: 'New chat', you: '', reply: '' });
    const mine = turn;
    setTimeout(() => mine === turn && update({ state: 'idle', reply: GREETING }), 1500);
    return;
  }
  const found = (await allThreads()).map(forPet).find((t) => t.id === id);
  if (!found) throw new HttpError(404, 'That chat is not in Pablo\'s project.');
  turn += 1;
  config.threadId = id;
  saveConfig(config);
  update({ state: 'idle', title: found.title, you: '', reply: await latestAssistantText() });
}

// ---------- other sessions ----------

let sessions = null; // the watcher, once the server is up

const sessionLine = (s) => `${s.name}. ${{ working: 'Working', waiting: 'Needs you', idle: 'Idle' }[s.state]}.`;
const forList = ({ id, source, name, where, state }) => ({ id, source, name, where, state });

function findSession(id) {
  const found = sessions?.state.list.find((s) => s.id === id);
  if (!found) throw new HttpError(404, 'That session has ended.');
  return found;
}

// ---------- voice (T3 Code's built-in speech-to-text) ----------

let session = null; // { token, sessionId, origin }

/** T3 Code's address on this Mac, from the file its server keeps while it runs. */
function t3Origin() {
  const home = process.env.T3CODE_HOME || join(homedir(), '.t3');
  let port;
  try {
    port = JSON.parse(readFileSync(join(home, 'userdata', 'server-runtime.json'), 'utf8')).port;
  } catch {}
  if (!Number.isInteger(port)) throw new HttpError(502, 'Open T3 Code on your Mac.');
  // Always this Mac: `t3 mcp url` can give T3's internet relay, and recordings must not go there.
  return `http://127.0.0.1:${port}`;
}

async function t3Session() {
  if (session) return session;
  const origin = t3Origin();
  const result = await t3([
    'auth', 'session', 'issue',
    '--scope', 'orchestration:read', '--scope', 'orchestration:operate',
    '--ttl', '7d', '--label', 'pablo bridge', '--json',
  ]);
  const data = parseJson(result.out);
  if (!data?.token) throw new HttpError(502, t3Error(result));
  session = { token: data.token, sessionId: data.sessionId, origin };
  return session;
}

async function t3Fetch(path, init = {}) {
  for (let attempt = 0; ; attempt++) {
    const { token, origin } = await t3Session();
    let response;
    try {
      response = await fetch(origin + path, {
        ...init,
        headers: { ...init.headers, authorization: `Bearer ${token}` },
        signal: AbortSignal.timeout(90_000),
      });
    } catch {
      session = null; // T3 Code may have restarted on another port
      if (attempt === 0) continue;
      throw new HttpError(502, 'Could not reach T3 Code.');
    }
    if (response.status === 401 && attempt === 0) {
      session = null;
      continue;
    }
    return response;
  }
}

/** Ready-made reason why voice can't work, or null when it can. */
async function voiceProblem() {
  const response = await t3Fetch('/api/voice/status');
  if (!response.ok) return `T3 Code voice is unavailable (${response.status}).`;
  const status = await response.json();
  if (!status.supported) return 'T3 Code voice is not supported on this Mac.';
  if (status.state === 'missing-model') {
    return 'Download a speech model in T3 Code: Settings > Voice.';
  }
  return null;
}

/** T3's request body: [uint32 options length | pcm16 flag][options JSON][16 kHz mono PCM16]. */
export function speechRequest(pcm) {
  const options = Buffer.from(
    JSON.stringify({
      speechLanguage: 'auto',
      speechTranslateToEnglish: false,
      speechCustomWords: [],
      speechRemoveFillerWords: true,
      speechSilenceFiltering: true,
    }),
  );
  const header = Buffer.alloc(4);
  header.writeUInt32LE((options.length | 0x80000000) >>> 0);
  return Buffer.concat([header, options, pcm]);
}

async function transcribe(pcm) {
  if (pcm.length < 16000 || pcm.length % 2 !== 0) throw new HttpError(400, 'Recording too short.');
  const problem = await voiceProblem();
  if (problem) throw new HttpError(503, problem);
  const response = await t3Fetch('/api/voice/transcribe', {
    method: 'POST',
    headers: { 'content-type': 'application/octet-stream' },
    body: speechRequest(pcm),
  });
  if (!response.ok) throw new HttpError(502, `T3 Code could not transcribe (${response.status}).`);
  const { text } = await response.json();
  return forScreen(text, MAX_TEXT_CHARS);
}

// ---------- spoken replies ----------

/** The samples inside a WAV file: macOS adds padding chunks, so walk through them. */
function wavSamples(file) {
  let at = 12;
  while (at + 8 <= file.length) {
    const size = file.readUInt32LE(at + 4);
    if (file.toString('ascii', at, at + 4) === 'data') return file.subarray(at + 8, at + 8 + size);
    at += 8 + size + (size % 2);
  }
  throw new Error('No sound in the file.');
}

// George runs beside the bridge (george.py) and stays loaded. He ends when the bridge does.
let george = null; // { child, ready, next }

const georgeInstalled = () =>
  ['venv/bin/python', 'kokoro-v1.0.onnx', 'voices-v1.0.bin'].every((f) => existsSync(join(VOICE_DIR, f)));

function startGeorge() {
  if (george) return george;
  const child = spawn(join(VOICE_DIR, 'venv/bin/python'), ['-I', join(HERE, 'george.py'), VOICE_DIR], {
    stdio: ['pipe', 'pipe', 'pipe'],
  });
  const waiting = [];
  const next = () => new Promise((done, fail) => waiting.push({ done, fail }));
  const self = { child, next };
  let complaints = '';
  child.stderr.on('data', (d) => (complaints = (complaints + d).slice(-500)));
  createInterface({ input: child.stdout }).on('line', (line) => {
    const request = waiting.shift();
    if (line === 'ready' || line === 'ok') request?.done();
    else request?.fail(new Error(line));
  });
  const gone = () => {
    if (george === self) george = null;
    const why = complaints.trim().split('\n').at(-1) || 'He stopped.';
    for (const request of waiting.splice(0)) request.fail(new Error(why));
  };
  child.on('error', gone);
  child.on('close', gone);
  child.stdin.on('error', () => {});
  self.ready = next();
  self.ready.catch(() => {});
  george = self;
  return self;
}

async function georgeSpeak(text, file) {
  const helper = startGeorge();
  const timer = setTimeout(() => helper.child.kill(), GEORGE_TIMEOUT_MS);
  try {
    await helper.ready;
    const done = helper.next();
    helper.child.stdin.write(JSON.stringify({ text, out: file }) + '\n');
    await done;
    return readFileSync(file).subarray(0, MAX_SPEECH_BYTES);
  } finally {
    clearTimeout(timer);
  }
}

async function macSpeak(text, voice, file) {
  const run = (name) =>
    new Promise((done, fail) => {
      const args = ['-o', file, '--data-format=LEI16@16000', '-f', '-'];
      const child = spawn(SAY_BIN, name ? ['-v', name, ...args] : args, { stdio: ['pipe', 'ignore', 'ignore'] });
      child.on('error', fail);
      child.on('close', (code) => (code === 0 ? done() : fail(new Error('The Mac could not speak.'))));
      child.stdin.on('error', () => {});
      child.stdin.end(text);
    });
  // If the chosen voice is not installed, use the Mac's default one.
  await run(voice).catch(() => run(null));
  return wavSamples(readFileSync(file)).subarray(0, MAX_SPEECH_BYTES);
}

/** Text to 16 kHz mono PCM16: George, or the Mac's own voice if chosen or if he can't. */
export async function speak(text) {
  const dir = mkdtempSync(join(tmpdir(), 'pablo-'));
  const voice = savedVoice() ?? GEORGE;
  try {
    if (voice === GEORGE && georgeInstalled()) {
      try {
        return await georgeSpeak(text, join(dir, 'george.pcm'));
      } catch (error) {
        console.error(`George: ${error.message} Using the Mac voice instead.`);
      }
    }
    return await macSpeak(text, voice === GEORGE ? 'Daniel' : voice, join(dir, 'say.wav'));
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

// ---------- HTTP server for the pet ----------

class HttpError extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

const digest = (value) => createHash('sha256').update(String(value)).digest();
const authorized = (req) => timingSafeEqual(digest(req.headers['x-pet-token']), digest(config.token));

function readBody(req, limit) {
  return new Promise((done, fail) => {
    const chunks = [];
    let size = 0;
    req.on('data', (chunk) => {
      size += chunk.length;
      if (size > limit) {
        fail(new HttpError(413, 'Too long.'));
        req.destroy();
      } else chunks.push(chunk);
    });
    req.on('end', () => done(Buffer.concat(chunks)));
    req.on('error', fail);
  });
}

async function readJson(req) {
  try {
    return JSON.parse((await readBody(req, 8192)).toString('utf8') || '{}');
  } catch (error) {
    throw error instanceof HttpError ? error : new HttpError(400, 'Bad request.');
  }
}

async function route(req) {
  const path = req.url.split('?')[0];
  if (req.method === 'GET' && path === '/v1/state') {
    const d = new Date(); // the pet has no clock of its own until we tell it the local time
    const clock = d.getHours() * 3600 + d.getMinutes() * 60 + d.getSeconds();
    return { ...chat, clock, event: sessions?.state.event };
  }
  const query = new URL(req.url, 'http://pet').searchParams;
  if (req.method === 'GET' && path === '/v1/sessions') {
    return { sessions: (sessions?.state.list ?? []).map(forList) };
  }
  if (req.method === 'GET' && path === '/v1/session') {
    const s = findSession(query.get('id'));
    return { ...forList(s), summary: s.summary };
  }
  if (req.method === 'POST' && path === '/v1/model') {
    const { model } = await readJson(req);
    if (!Object.hasOwn(BRAINS, model)) throw new HttpError(400, 'Unknown model.');
    if (config.provider !== 'claudeAgent') throw new HttpError(409, 'This project does not use Claude.');
    config.model = BRAINS[model];
    saveConfig(config);
    return chat;
  }
  if (req.method === 'GET' && path === '/v1/speech') {
    if (query.has('session')) {
      const s = findSession(query.get('session'));
      return speak(`${sessionLine(s)} ${s.summary || 'No reply yet.'}`);
    }
    if (chat.state === 'thinking' || !chat.reply) throw new HttpError(404, 'Nothing to say.');
    return speak(chat.reply);
  }
  if (req.method === 'GET' && path === '/v1/threads') {
    const offset = Number(query.get('offset')) || 0;
    return listThreads(Math.max(0, Math.floor(offset)));
  }
  if (req.method === 'POST' && path === '/v1/thread') {
    await selectThread((await readJson(req)).id);
    return chat;
  }
  if (req.method === 'POST' && path === '/v1/chat') {
    const text = String((await readJson(req)).text ?? '').trim();
    if (!text || text.length > MAX_TEXT_CHARS) throw new HttpError(400, 'Empty or too long.');
    if (chat.state === 'thinking') throw new HttpError(409, 'Still working on the last one.');
    sendMessage(text).catch((e) => update({ state: 'error', reply: forScreen(e.message) }));
    return chat;
  }
  if (req.method === 'POST' && path === '/v1/voice') {
    return { text: await transcribe(await readBody(req, MAX_AUDIO_BYTES)) };
  }
  throw new HttpError(404, 'Not found.');
}

const server = createServer(async (req, res) => {
  let status = 200;
  let body;
  try {
    if (!authorized(req)) throw new HttpError(401, 'Wrong Pablo token.');
    body = await route(req);
  } catch (error) {
    status = error.status || 500;
    body = { error: forScreen(error.message, 200) };
    if (status >= 500) console.error(`${req.method} ${req.url}: ${error.message}`);
  }
  const sound = Buffer.isBuffer(body);
  const data = sound ? body : Buffer.from(JSON.stringify(body));
  res.writeHead(status, {
    'content-type': sound ? 'application/octet-stream' : 'application/json',
    'content-length': data.length,
    connection: 'close',
  });
  res.end(data);
});

// ---------- setup ----------

function run(command, args) {
  try {
    return execFileSync(command, args, { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
  } catch {
    return '';
  }
}

function addresses() {
  const all = Object.entries(networkInterfaces()).flatMap(([name, list]) =>
    list.filter((a) => a.family === 'IPv4' && !a.internal).map((a) => ({ name, ip: a.address })),
  );
  const isTailscale = (ip) => {
    const [a, b] = ip.split('.').map(Number);
    return a === 100 && b >= 64 && b < 128;
  };
  const lan = all.find((a) => a.name.startsWith('en') && !isTailscale(a.ip))?.ip ?? '';
  const tailnet = all.find((a) => isTailscale(a.ip))?.ip ?? '';
  const name = run('scutil', ['--get', 'LocalHostName']);
  return { lan, tailnet, mdns: name ? `${name}.local` : '' };
}

/** Write the connection details the firmware is compiled with. */
function writeFirmwareHeader() {
  const { lan, tailnet, mdns } = addresses();
  const q = (value) => JSON.stringify(value);
  mkdirSync(dirname(HEADER_FILE), { recursive: true });
  writeFileSync(
    HEADER_FILE,
    `// Generated by "pet-bridge.mjs setup". Contains Pablo's secret token: do not share.
#pragma once
#define PET_TOKEN      ${q(config.token)}
#define PET_PORT       ${config.port}
#define PET_HOST_MDNS  ${q(mdns)}
#define PET_HOST_LAN   ${q(lan)}
#define PET_HOST_TAIL  ${q(tailnet)}
`,
    { mode: 0o600 },
  );
  console.log(`Wrote ${HEADER_FILE}`);
  console.log(`  home network:  ${mdns || '(none)'} / ${lan || '(none)'}`);
  console.log(`  tailscale:     ${tailnet || '(Tailscale is off on this Mac)'}`);
}

/** The model T3 Code itself marks as default for this provider, from its local cache. */
function defaultModel(provider) {
  const home = process.env.T3CODE_HOME || join(homedir(), '.t3');
  try {
    const cache = JSON.parse(readFileSync(join(home, 'caches', `${provider}.json`), 'utf8'));
    return (cache.models.find((m) => m.isDefault) ?? cache.models[0])?.slug ?? null;
  } catch {
    return null;
  }
}

async function setup(args) {
  const option = (name) => {
    const at = args.indexOf(name);
    return at >= 0 ? args[at + 1] : undefined;
  };
  if (option('--project')) {
    const project = resolve(option('--project'));
    if (project !== config.project) config.threadId = null;
    config.project = project;
  }
  config.provider = option('--provider') ?? config.provider ?? 'claudeAgent';
  config.model =
    option('--model') ??
    config.model ??
    (config.provider === 'claudeAgent' ? DEFAULT_MODEL : defaultModel(config.provider));
  mkdirSync(config.project, { recursive: true });
  config.project = realpathSync(config.project);
  // The default folder sits inside the PabloOS repository. Give it its own, so that
  // anything the agent or T3 Code does with git there stays out of PabloOS.
  if (existsSync(DEFAULT_PROJECT) && config.project === realpathSync(DEFAULT_PROJECT) && !existsSync(join(config.project, '.git'))) {
    try {
      execFileSync('git', ['init', '-q'], { cwd: config.project, stdio: 'ignore' });
    } catch {
      console.log('Could not run "git init" in the project folder; continuing without it.');
    }
  }
  const readable = args.flatMap((a, i) => (a === '--read' && args[i + 1] ? [realpathSync(resolve(args[i + 1]))] : []));
  writeRules();
  saveConfig(config);
  writeFirmwareHeader();
  console.log(`Pablo's project folder: ${config.project}`);
  console.log(`New chats use: ${config.provider} / ${config.model ?? "the project's default"}`);
  const added = await t3(['project', 'add', config.project, ...readable.flatMap((f) => ['--track', f])]);
  if (added.code === 0) console.log('Added it to T3 Code.');
  else if (/AlreadyExists|already exists/i.test(added.err + added.out)) {
    console.log('It is already in T3 Code.');
    if (readable.length) console.log('To add --read folders, remove the project in T3 Code (deletes its chats), then run setup again.');
  } else console.log(`T3 Code said: ${t3Error(added)}`);
  try {
    await supervise();
    console.log('Pablo can read. Anything else waits for your OK in T3 Code.');
  } catch (error) {
    console.log(`Could not set Pablo's project to Supervised: ${error.message}`);
    console.log('He will not answer until it is. Open T3 Code and run setup again.');
    process.exitCode = 1;
  }
  if (session?.sessionId) await t3(['auth', 'session', 'revoke', session.sessionId]);
}

function writeRules() {
  const settings = readSettings(rulesFile());
  const ask = [...new Set([...(settings.permissions?.ask ?? []), ...ASK_RULES])];
  writeSettings(rulesFile(), { ...settings, autoMemoryEnabled: false, permissions: { ...settings.permissions, ask } });
}

/** Make "Supervised" the mode every new chat in Pablo's project starts in. */
async function supervise() {
  const id = await projectId();
  if (!id) throw new Error('the project is not in T3 Code.');
  const settings = readSettings(t3SettingsFile());
  const overrides = { ...settings.projectSettingsOverrides };
  overrides[id] = { ...overrides[id], defaultRuntimeMode: SUPERVISED };
  writeSettings(t3SettingsFile(), { ...settings, projectSettingsOverrides: overrides });
}

// ---------- choosing a voice ----------

/** `voice` lists the voices; `voice <name>` picks one and lets you hear it. */
async function voiceCommand(name) {
  const voices = run(SAY_BIN, ['-v', '?'])
    .split('\n')
    .map((line) => line.match(/^(.+?)\s+([a-z]{2}_[A-Z0-9]+)\s+#/))
    .filter(Boolean)
    .map(([, voice, language]) => ({ voice, language }));
  if (!name) {
    console.log(`Current voice: ${savedVoice() ?? GEORGE}\n`);
    console.log(`  ${GEORGE}  (British, Kokoro, ${georgeInstalled() ? 'installed' : 'run install-voice.sh first'})`);
    console.log('\nEnglish voices on this Mac:');
    for (const v of voices.filter((v) => v.language.startsWith('en'))) console.log(`  ${v.voice}  (${v.language})`);
    console.log('\nPick one:  node pet-bridge.mjs voice Samantha');
    return;
  }
  if (name.toLowerCase() === GEORGE.toLowerCase()) {
    if (!georgeInstalled()) {
      console.log('George is not installed. Run t3-pet/bridge/install-voice.sh first.');
      process.exitCode = 1;
      return;
    }
    writeConfig({ ...config, voice: GEORGE });
    console.log('Pablo now speaks as George.');
    await hear('Hello, I am Pablo.');
    return;
  }
  const found = voices.find((v) => v.voice.toLowerCase() === name.toLowerCase());
  if (!found) {
    console.log(`No voice called "${name}". Run "voice" alone to see the list.`);
    process.exitCode = 1;
    return;
  }
  writeConfig({ ...config, voice: found.voice });
  console.log(`Pablo now speaks as ${found.voice}.`);
  run(SAY_BIN, ['-v', found.voice, 'Hello, I am Pablo.']);
}

/** Play a sentence on the Mac in the chosen voice. */
async function hear(text) {
  const sound = await speak(text);
  george?.child.kill();
  const header = Buffer.alloc(44);
  header.write('RIFF', 0);
  header.writeUInt32LE(36 + sound.length, 4);
  header.write('WAVEfmt ', 8);
  [16, 0x00010001, 16000, 32000, 0x00100002].forEach((v, i) => header.writeUInt32LE(v, 16 + 4 * i));
  header.write('data', 36);
  header.writeUInt32LE(sound.length, 40);
  const dir = mkdtempSync(join(tmpdir(), 'pablo-'));
  writeFileSync(join(dir, 'hear.wav'), Buffer.concat([header, sound]));
  run('/usr/bin/afplay', [join(dir, 'hear.wav')]);
  rmSync(dir, { recursive: true, force: true });
}

// ---------- start ----------

const isMain = process.argv[1] && realpathSync(process.argv[1]) === fileURLToPath(import.meta.url);
if (isMain) {
  if (process.argv[2] === 'setup') {
    await setup(process.argv.slice(3));
  } else if (process.argv[2] === 'voice') {
    await voiceCommand(process.argv.slice(3).join(' '));
  } else {
    saveConfig(config);
    server.listen(config.port, '0.0.0.0', async () => {
      console.log(`Pablo bridge on port ${config.port}. Project: ${config.project}`);
      console.log('Press Ctrl+C to stop.');
      sessions = watchSessions({ folder: config.project, clean: forScreen, deps: { t3, t3Get, parseJson } });
      try {
        const problem = await voiceProblem();
        console.log(problem ? `Voice: ${problem}` : 'Voice: ready.');
      } catch (error) {
        console.log(`Voice: ${error.message}`);
      }
      const voice = savedVoice() ?? GEORGE;
      if (voice !== GEORGE) console.log(`Speaking: ${voice}.`);
      else if (!georgeInstalled()) console.log('Speaking: Daniel. For George, run t3-pet/bridge/install-voice.sh');
      else {
        startGeorge().ready.then(
          () => console.log('Speaking: George.'),
          (error) => console.log(`George did not start (${error.message}). Using the Mac voice.`),
        );
      }
    });
    const stop = async () => {
      george?.child.kill();
      sessions?.stop();
      if (session?.sessionId) await t3(['auth', 'session', 'revoke', session.sessionId]);
      process.exit(0);
    };
    process.on('SIGINT', stop);
    process.on('SIGTERM', stop);
    process.on('SIGHUP', stop); // the Terminal window was closed
  }
}
