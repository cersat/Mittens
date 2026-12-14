#!/usr/bin/env node
/*
 * Веб-доска для игры с Mittens.
 *
 *   node server.js
 *
 * Страница: http://127.0.0.1/355/567/7185/
 * (порт 80; если он занят или нужны права, сервер займёт 8080 и напишет адрес в консоли)
 *
 * Переменные окружения:
 *   PORT      порт (по умолчанию 80)
 *   MITTENS   путь к движку (по умолчанию mittens рядом с server.js)
 *   THREADS   число потоков поиска (по умолчанию до 4)
 *   HASH      размер таблицы транспозиций, МБ (по умолчанию 256)
 *   SYZYGY    папка с таблицами Syzygy (или папка syzygy рядом с server.js)
 *   BOOK      дебютная книга Polyglot (или book.bin рядом с server.js)
 *
 * Зависимостей нет, нужен только Node.
 */
"use strict";

const http = require("http");
const fs = require("fs");
const path = require("path");
const os = require("os");
const { spawn } = require("child_process");

const BASE = "/355/567/7185/";
const HOST = "127.0.0.1";
const WANT_PORT = Number(process.env.PORT) || 80;

function findEngine() {
	const exe = process.platform === "win32" ? "mittens.exe" : "mittens";
	const cands = [process.env.MITTENS, path.join(__dirname, exe), path.join(__dirname, "..", exe)];
	for (const c of cands) {
		if (c && fs.existsSync(c)) return c;
	}
	return null;
}

/* ---------- движок ---------- */

class Engine {
	constructor(file) {
		this.file = file;
		this.proc = null;
		this.buf = "";
		this.waiter = null;
		this.queue = Promise.resolve();
		this.strengthKey = null;
		this.start();
	}

	start() {
		this.proc = spawn(this.file, [], { stdio: ["pipe", "pipe", "inherit"] });
		this.buf = "";
		this.strengthKey = null;
		this.proc.stdout.on("data", (d) => {
			this.buf += d.toString();
			let i;
			while ((i = this.buf.indexOf("\n")) >= 0) {
				const line = this.buf.slice(0, i).replace(/\r$/, "");
				this.buf = this.buf.slice(i + 1);
				if (this.waiter) this.waiter(line);
			}
		});
		this.proc.on("exit", () => {
			this.proc = null;
			if (this.waiter) this.waiter(null);
		});
		this.send("uci");
		const here = __dirname;
		const threads = Number(process.env.THREADS) || Math.max(1, Math.min(4, os.cpus().length));
		this.send("setoption name Threads value " + threads);
		this.send("setoption name Hash value " + (Number(process.env.HASH) || 256));
		this.send("setoption name Taunts value false");
		this.send("setoption name OpponentStyle value true");
		const syz = process.env.SYZYGY || (fs.existsSync(path.join(here, "syzygy")) ? path.join(here, "syzygy") : "");
		if (syz) this.send("setoption name SyzygyPath value " + syz);
		const book = process.env.BOOK || (fs.existsSync(path.join(here, "book.bin")) ? path.join(here, "book.bin") : "");
		if (book) this.send("setoption name BookFile value " + book);
		this.send("isready");
	}

	send(s) {
		if (this.proc && this.proc.stdin.writable) this.proc.stdin.write(s + "\n");
	}

	/* один запрос хода; запросы идут строго по очереди */
	go(moves, movetime, elo) {
		const run = () =>
			new Promise((resolve, reject) => {
				if (!this.proc) this.start();
				const key = elo ? "elo" + elo : "full";
				if (key !== this.strengthKey) {
					this.strengthKey = key;
					if (elo) {
						this.send("setoption name UCI_LimitStrength value true");
						this.send("setoption name UCI_Elo value " + elo);
					} else {
						this.send("setoption name UCI_LimitStrength value false");
					}
				}
				let score = null;
				let book = false;
				let depth = 0;
				const timer = setTimeout(() => {
					this.waiter = null;
					if (this.proc) this.proc.kill();
					this.proc = null;
					reject(new Error("engine timeout"));
				}, movetime + 8000);
				this.waiter = (line) => {
					if (line === null) {
						clearTimeout(timer);
						this.waiter = null;
						reject(new Error("engine exited"));
						return;
					}
					if (line.startsWith("info string book move")) book = true;
					if (line.startsWith("info depth")) {
						const d = line.match(/ depth (\d+)/);
						const m = line.match(/ score (cp|mate) (-?\d+)/);
						if (d) depth = Number(d[1]);
						if (m) score = m[1] === "cp" ? { cp: Number(m[2]) } : { mate: Number(m[2]) };
					}
					if (line.startsWith("bestmove")) {
						const best = line.split(/\s+/)[1];
						/* после хода движок разбирает ход соперника; спрашиваем итог его разбора */
						this.waiter = (l2) => {
							if (l2 === null) {
								clearTimeout(timer);
								this.waiter = null;
								reject(new Error("engine exited"));
								return;
							}
							if (!l2.startsWith("style:")) return;
							clearTimeout(timer);
							this.waiter = null;
							const g = (re) => { const m = l2.match(re); return m ? Number(m[1]) : 0; };
							const style = {
								n: g(/ n=(\d+)/),
								accuracy: g(/ accuracy=(\d+)/),
								avgLoss: g(/ avg_loss=([\d.]+)/),
								lastLoss: g(/ last_loss=(-?\d+)/),
								engine: l2.indexOf("engine-like") >= 0
							};
							resolve({ best: best === "0000" ? null : best, score, depth, book, style });
						};
						this.send("style");
					}
				};
				if (moves.length <= 1) this.send("ucinewgame");
				this.send("position startpos" + (moves.length ? " moves " + moves.join(" ") : ""));
				this.send("go movetime " + movetime);
			});
		const p = this.queue.then(run, run);
		this.queue = p.catch(() => {});
		return p;
	}
}

/* ---------- страница ---------- */

const PAGE = String.raw`<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Play Mittens</title>
<style>
:root {
	--bg: #14161b;
	--panel: #1c1f26;
	--panel2: #232731;
	--line: #2d3240;
	--text: #e6e8ee;
	--dim: #9097a6;
	--accent: #e0a93b;
	--light: #d8c9a8;
	--dark: #9b7a57;
	--last: rgba(224, 169, 59, 0.45);
	--check: rgba(214, 62, 62, 0.65);
}
* { box-sizing: border-box; }
html, body { margin: 0; background: var(--bg); color: var(--text); font-family: system-ui, "Segoe UI", Roboto, sans-serif; }
body { min-height: 100vh; display: flex; justify-content: center; padding: 16px; }
.app { display: flex; gap: 16px; width: 100%; max-width: 1180px; align-items: flex-start; flex-wrap: wrap; }
.boardwrap { flex: 1 1 520px; min-width: 300px; max-width: 760px; }
.side { flex: 1 1 340px; min-width: 300px; display: flex; flex-direction: column; gap: 12px; }
.card { background: var(--panel); border: 1px solid var(--line); border-radius: 12px; padding: 14px; }
#board { width: 100%; height: auto; display: block; border-radius: 8px; user-select: none; touch-action: manipulation; }
.who { display: flex; align-items: center; justify-content: space-between; padding: 6px 4px; color: var(--dim); font-size: 14px; }
.who b { color: var(--text); font-weight: 600; }
.mittens { display: flex; gap: 12px; align-items: stretch; }
.avatar { width: 112px; flex: none; filter: drop-shadow(0 3px 5px rgba(0,0,0,0.5)); }
.bubble { position: relative; flex: 1; background: var(--panel2); border: 1px solid var(--line); border-radius: 12px; padding: 10px 12px; font-size: 15px; line-height: 1.4; min-height: 70px; display: flex; align-items: center; }
.bubble::before { content: ""; position: absolute; left: -8px; top: 24px; width: 14px; height: 14px; background: var(--panel2); border-left: 1px solid var(--line); border-bottom: 1px solid var(--line); transform: rotate(45deg); }
#status { font-size: 14px; color: var(--dim); margin-top: 8px; min-height: 20px; }
#status.hot { color: var(--accent); }
.row { display: flex; gap: 8px; flex-wrap: wrap; align-items: center; }
button { background: var(--panel2); color: var(--text); border: 1px solid var(--line); border-radius: 8px; padding: 8px 12px; font-size: 14px; cursor: pointer; }
button:hover { border-color: var(--accent); }
button.primary { background: var(--accent); color: #1a1405; border-color: var(--accent); font-weight: 600; }
button:disabled { opacity: 0.45; cursor: default; }
label { font-size: 13px; color: var(--dim); display: block; margin-bottom: 4px; }
input[type=range] { width: 100%; accent-color: var(--accent); }
select { background: var(--panel2); color: var(--text); border: 1px solid var(--line); border-radius: 8px; padding: 7px 8px; font-size: 14px; }
.ctl { margin-top: 10px; }
.ctl .val { color: var(--text); float: right; }
#moves { max-height: 230px; overflow-y: auto; font-family: ui-monospace, Consolas, monospace; font-size: 14px; display: grid; grid-template-columns: 34px 1fr 1fr; gap: 2px 8px; }
#moves .n { color: var(--dim); }
#moves .cur { color: var(--accent); }
.eng { font-size: 12px; color: var(--dim); margin-top: 6px; }
.promo { position: fixed; inset: 0; background: rgba(0, 0, 0, 0.6); display: none; align-items: center; justify-content: center; z-index: 10; }
.promo.on { display: flex; }
.promo .box { background: var(--panel); border: 1px solid var(--line); border-radius: 12px; padding: 14px; display: flex; gap: 10px; }
.promo svg { width: 76px; height: 76px; background: var(--light); border-radius: 8px; cursor: pointer; }
.promo svg:hover { background: var(--accent); }
h1 { font-size: 18px; margin: 0 0 8px; }
.small { font-size: 12px; color: var(--dim); }
.mood-lid { display: none; }
.smug .mood-lid { display: block; }
.angry .brow { display: block; }
.brow { display: none; }
</style>
</head>
<body>
<div class="app">
	<div class="boardwrap">
		<div class="who"><span id="topName"><b>Mittens</b></span><span id="topInfo"></span></div>
		<svg id="board" viewBox="0 0 800 800" xmlns="http://www.w3.org/2000/svg"></svg>
		<div class="who"><span id="botName"><b>You</b></span><span id="botInfo"></span></div>
	</div>
	<div class="side">
		<div class="card">
			<div class="mittens">
				<svg class="avatar" id="avatar" viewBox="0 0 100 100" xmlns="http://www.w3.org/2000/svg">
					<defs>
						<radialGradient id="fur" cx="50%" cy="38%" r="70%"><stop offset="0" stop-color="#ffb04d"/><stop offset="0.65" stop-color="#f0902f"/><stop offset="1" stop-color="#cf6d1c"/></radialGradient>
						<radialGradient id="iris" cx="50%" cy="40%" r="60%"><stop offset="0" stop-color="#d9f59a"/><stop offset="0.7" stop-color="#8fcb4f"/><stop offset="1" stop-color="#4d8f2c"/></radialGradient>
						<radialGradient id="muz" cx="50%" cy="50%" r="50%"><stop offset="0" stop-color="#fff3df"/><stop offset="1" stop-color="#ffe0b8"/></radialGradient>
					</defs>
					<path d="M12 62 C8 50 10 40 13 32 L14 9 Q15.5 0.5 21 3 L42 22 Q50 19 58 22 L79 3 Q84.5 0.5 86 9 L87 32 C90 40 92 50 88 62 Q94 68 86 74 Q84 84 72 87 Q50 96 28 87 Q16 84 14 74 Q6 68 12 62 Z" fill="url(#fur)" stroke="#c0601a" stroke-width="1" stroke-linejoin="round"/>
					<path d="M19 31 L19.5 12 Q20 8 23.5 10.5 L36 24 Q27 24 19 31 Z" fill="#f7b8a0"/>
					<path d="M81 31 L80.5 12 Q80 8 76.5 10.5 L64 24 Q73 24 81 31 Z" fill="#f7b8a0"/>
					<path d="M22 28 Q21.5 20 23 14 M26 26 Q26.5 21 28.5 19 M78 28 Q78.5 20 77 14 M74 26 Q73.5 21 71.5 19" stroke="#fff3df" stroke-width="1.2" stroke-linecap="round" fill="none"/>
					<path d="M19 31 Q28 22 42 22 M81 31 Q72 22 58 22" stroke="#cf6d1c" stroke-width="1.6" fill="none" stroke-linecap="round" opacity="0.7"/>
					<path d="M50 30 L50 44 M40 32 L43 43 M60 32 L57 43" stroke="#b8561a" stroke-width="2.6" stroke-linecap="round" fill="none"/>
					<path d="M13 56 L22 58 M12 63 L21 63 M87 56 L78 58 M88 63 L79 63" stroke="#b8561a" stroke-width="2.2" stroke-linecap="round"/>
					<ellipse cx="50" cy="72" rx="15" ry="11" fill="url(#muz)"/>
					<ellipse cx="34" cy="56" rx="13" ry="14" fill="#1b1b1b"/>
					<ellipse cx="66" cy="56" rx="13" ry="14" fill="#1b1b1b"/>
					<ellipse cx="34" cy="56" rx="11.5" ry="12.5" fill="url(#iris)"/>
					<ellipse cx="66" cy="56" rx="11.5" ry="12.5" fill="url(#iris)"/>
					<ellipse id="pupL" cx="34" cy="57" rx="7" ry="9" fill="#101010"/>
					<ellipse id="pupR" cx="66" cy="57" rx="7" ry="9" fill="#101010"/>
					<circle cx="29.5" cy="51.5" r="3.4" fill="#fff"/><circle cx="61.5" cy="51.5" r="3.4" fill="#fff"/>
					<circle cx="38" cy="62" r="1.6" fill="#fff" opacity="0.9"/><circle cx="70" cy="62" r="1.6" fill="#fff" opacity="0.9"/>
					<g class="mood-lid"><path d="M19 56 Q19 40 34 41 Q49 40 49 56 L49 53 Q34 50 19 53 Z" fill="#e0801f"/><path d="M51 56 Q51 40 66 41 Q81 40 81 56 L81 53 Q66 50 51 53 Z" fill="#e0801f"/><path d="M20 53 Q34 50 48 53 M52 53 Q66 50 80 53" stroke="#5a2a08" stroke-width="2" fill="none" stroke-linecap="round"/></g>
					<g class="brow"><path d="M22 44 L46 51" stroke="#5a2a08" stroke-width="4" stroke-linecap="round"/><path d="M78 44 L54 51" stroke="#5a2a08" stroke-width="4" stroke-linecap="round"/></g>
					<path d="M46 67 Q50 65 54 67 Q53 71 50 73 Q47 71 46 67 Z" fill="#e8808a"/>
					<path d="M50 73 L50 75" stroke="#3a1a1a" stroke-width="1.6" stroke-linecap="round"/>
					<path id="mouth" d="M50 75 Q45 80 40 76 M50 75 Q55 80 60 76" stroke="#3a1a1a" stroke-width="2" fill="none" stroke-linecap="round"/>
					<path d="M2 62 Q14 62 27 67 M3 72 Q15 70 27 71 M98 62 Q86 62 73 67 M97 72 Q85 70 73 71" stroke="#fff6e8" stroke-width="1.3" stroke-linecap="round" fill="none"/>
				</svg>
				<div class="bubble" id="bubble">Meow! Pick a side and press New game. I like chess. Hehehe.</div>
			</div>
			<div id="status"></div>
			<div class="eng" id="eng"></div>
		</div>
		<div class="card">
			<h1>Game</h1>
			<div class="row">
				<button class="primary" id="newW">New game: White</button>
				<button class="primary" id="newB">Black</button>
				<button id="newR">Random</button>
			</div>
			<div class="row" style="margin-top:8px">
				<button id="undo">Take back</button>
				<button id="flip">Flip board</button>
				<button id="resign">Resign</button>
			</div>
			<div class="ctl">
				<label>Strength <span class="val" id="eloVal"></span></label>
				<input type="range" id="elo" min="1320" max="3200" step="10" value="3200">
			</div>
			<div class="ctl">
				<label>Thinking time per move <span class="val" id="timeVal"></span></label>
				<input type="range" id="time" min="200" max="15000" step="100" value="1500">
			</div>
			<div class="ctl row">
				<label style="margin:0"><input type="checkbox" id="voice" checked> Mittens speaks</label>
				<label style="margin:0"><input type="checkbox" id="chat" checked> Mittens talks</label>
			</div>
			<div class="ctl">
				<label>Voice</label>
				<select id="voiceSel"></select>
			</div>
		</div>
		<div class="card">
			<h1>Moves</h1>
			<div id="moves"></div>
		</div>
		<div class="small">Strength 3200 means no limit. The browser needs one click on the page before it lets Mittens speak.</div>
	</div>
</div>
<div class="promo" id="promo"><div class="box" id="promoBox"></div></div>

<script>
"use strict";
var BASE = location.pathname.replace(/[^\/]*$/, "");

/* ====================== шахматные правила ====================== */
var FILES = "abcdefgh";
function sqName(s) { return FILES[s & 7] + ((s >> 3) + 1); }
function sqFrom(n) { return (n.charCodeAt(0) - 97) + 8 * (n.charCodeAt(1) - 49); }
function newState() {
	var b = [];
	for (var i = 0; i < 64; i++) b.push(null);
	var back = "RNBQKBNR";
	for (var f = 0; f < 8; f++) {
		b[f] = "w" + back[f];
		b[8 + f] = "wP";
		b[48 + f] = "bP";
		b[56 + f] = "b" + back[f];
	}
	return { b: b, turn: "w", c: { wK: true, wQ: true, bK: true, bQ: true }, ep: -1, half: 0, full: 1 };
}

var KN = [[1, 2], [2, 1], [2, -1], [1, -2], [-1, -2], [-2, -1], [-2, 1], [-1, 2]];
var KG = [[1, 0], [1, 1], [0, 1], [-1, 1], [-1, 0], [-1, -1], [0, -1], [1, -1]];
var BD = [[1, 1], [1, -1], [-1, 1], [-1, -1]];
var RD = [[1, 0], [-1, 0], [0, 1], [0, -1]];

function attacked(b, sq, by) {
	var f = sq & 7, r = sq >> 3, i, d, x, y, p;
	var dir = by === "w" ? -1 : 1; /* пешка стороны by стоит на ряд ниже (для белых) */
	for (d = -1; d <= 1; d += 2) {
		x = f + d; y = r + dir;
		if (x >= 0 && x < 8 && y >= 0 && y < 8 && b[y * 8 + x] === by + "P") return true;
	}
	for (i = 0; i < 8; i++) {
		x = f + KN[i][0]; y = r + KN[i][1];
		if (x >= 0 && x < 8 && y >= 0 && y < 8 && b[y * 8 + x] === by + "N") return true;
		x = f + KG[i][0]; y = r + KG[i][1];
		if (x >= 0 && x < 8 && y >= 0 && y < 8 && b[y * 8 + x] === by + "K") return true;
	}
	for (i = 0; i < 4; i++) {
		for (var k = 0; k < 2; k++) {
			var dd = k ? RD[i] : BD[i];
			x = f + dd[0]; y = r + dd[1];
			while (x >= 0 && x < 8 && y >= 0 && y < 8) {
				p = b[y * 8 + x];
				if (p) {
					if (p[0] === by && (p[1] === "Q" || p[1] === (k ? "R" : "B"))) return true;
					break;
				}
				x += dd[0]; y += dd[1];
			}
		}
	}
	return false;
}

function findKing(b, c) {
	for (var i = 0; i < 64; i++) if (b[i] === c + "K") return i;
	return -1;
}
function inCheck(s, c) { return attacked(s.b, findKing(s.b, c), c === "w" ? "b" : "w"); }

function pseudo(s) {
	var out = [], b = s.b, me = s.turn, op = me === "w" ? "b" : "w";
	function add(from, to, extra) {
		var m = { from: from, to: to, cap: b[to] || null, promo: null, ep: false, castle: null, dbl: false };
		if (extra) for (var k in extra) m[k] = extra[k];
		out.push(m);
	}
	for (var sq = 0; sq < 64; sq++) {
		var p = b[sq];
		if (!p || p[0] !== me) continue;
		var t = p[1], f = sq & 7, r = sq >> 3, x, y, i, to;
		if (t === "P") {
			var dir = me === "w" ? 1 : -1, start = me === "w" ? 1 : 6, last = me === "w" ? 7 : 0;
			y = r + dir;
			if (y >= 0 && y < 8 && !b[y * 8 + f]) {
				if (y === last) { ["Q", "R", "B", "N"].forEach(function (q) { add(sq, y * 8 + f, { promo: q }); }); }
				else {
					add(sq, y * 8 + f);
					if (r === start && !b[(r + 2 * dir) * 8 + f]) add(sq, (r + 2 * dir) * 8 + f, { dbl: true });
				}
			}
			for (var dx = -1; dx <= 1; dx += 2) {
				x = f + dx;
				if (x < 0 || x > 7 || y < 0 || y > 7) continue;
				to = y * 8 + x;
				if (b[to] && b[to][0] === op) {
					if (y === last) { ["Q", "R", "B", "N"].forEach(function (q) { add(sq, to, { promo: q }); }); }
					else add(sq, to);
				} else if (to === s.ep) {
					add(sq, to, { ep: true, cap: op + "P" });
				}
			}
		} else if (t === "N" || t === "K") {
			var tab = t === "N" ? KN : KG;
			for (i = 0; i < 8; i++) {
				x = f + tab[i][0]; y = r + tab[i][1];
				if (x < 0 || x > 7 || y < 0 || y > 7) continue;
				to = y * 8 + x;
				if (!b[to] || b[to][0] === op) add(sq, to);
			}
			if (t === "K") {
				var home = me === "w" ? 4 : 60;
				if (sq === home && !attacked(b, home, op)) {
					if (s.c[me + "K"] && !b[home + 1] && !b[home + 2] && b[home + 3] === me + "R" &&
						!attacked(b, home + 1, op) && !attacked(b, home + 2, op)) add(sq, home + 2, { castle: "K" });
					if (s.c[me + "Q"] && !b[home - 1] && !b[home - 2] && !b[home - 3] && b[home - 4] === me + "R" &&
						!attacked(b, home - 1, op) && !attacked(b, home - 2, op)) add(sq, home - 2, { castle: "Q" });
				}
			}
		} else {
			var dirs = t === "B" ? BD : t === "R" ? RD : BD.concat(RD);
			for (i = 0; i < dirs.length; i++) {
				x = f + dirs[i][0]; y = r + dirs[i][1];
				while (x >= 0 && x < 8 && y >= 0 && y < 8) {
					to = y * 8 + x;
					if (b[to]) { if (b[to][0] === op) add(sq, to); break; }
					add(sq, to);
					x += dirs[i][0]; y += dirs[i][1];
				}
			}
		}
	}
	return out;
}

function apply(s, m) {
	var b = s.b.slice(), me = s.turn, p = b[m.from];
	var c = { wK: s.c.wK, wQ: s.c.wQ, bK: s.c.bK, bQ: s.c.bQ };
	b[m.from] = null;
	if (m.ep) b[m.to + (me === "w" ? -8 : 8)] = null;
	b[m.to] = m.promo ? me + m.promo : p;
	if (m.castle === "K") { b[m.to - 1] = b[m.to + 1]; b[m.to + 1] = null; }
	if (m.castle === "Q") { b[m.to + 1] = b[m.to - 2]; b[m.to - 2] = null; }
	if (p[1] === "K") { c[me + "K"] = false; c[me + "Q"] = false; }
	if (m.from === 0 || m.to === 0) c.wQ = false;
	if (m.from === 7 || m.to === 7) c.wK = false;
	if (m.from === 56 || m.to === 56) c.bQ = false;
	if (m.from === 63 || m.to === 63) c.bK = false;
	return {
		b: b, turn: me === "w" ? "b" : "w", c: c,
		ep: m.dbl ? (m.from + m.to) / 2 : -1,
		half: (p[1] === "P" || m.cap) ? 0 : s.half + 1,
		full: s.full + (me === "b" ? 1 : 0)
	};
}

function legal(s) {
	var me = s.turn;
	return pseudo(s).filter(function (m) { return !inCheck(apply(s, m), me); });
}

function uci(m) { return sqName(m.from) + sqName(m.to) + (m.promo ? m.promo.toLowerCase() : ""); }

function san(s, m, moves) {
	var p = s.b[m.from], t = p[1], out;
	if (m.castle) out = m.castle === "K" ? "O-O" : "O-O-O";
	else {
		out = "";
		if (t === "P") { if (m.cap) out += FILES[m.from & 7] + "x"; }
		else {
			out += t;
			var amb = moves.filter(function (o) { return o !== m && s.b[o.from] === p && o.to === m.to; });
			if (amb.length) {
				var sameF = amb.some(function (o) { return (o.from & 7) === (m.from & 7); });
				var sameR = amb.some(function (o) { return (o.from >> 3) === (m.from >> 3); });
				if (!sameF) out += FILES[m.from & 7];
				else if (!sameR) out += ((m.from >> 3) + 1);
				else out += sqName(m.from);
			}
			if (m.cap) out += "x";
		}
		out += sqName(m.to);
		if (m.promo) out += "=" + m.promo;
	}
	var n = apply(s, m), rep = legal(n);
	if (inCheck(n, n.turn)) out += rep.length ? "+" : "#";
	return out;
}

function insufficient(b) {
	var minors = [], other = false;
	for (var i = 0; i < 64; i++) {
		var p = b[i];
		if (!p || p[1] === "K") continue;
		if (p[1] === "N" || p[1] === "B") minors.push({ p: p, sq: i });
		else other = true;
	}
	if (other) return false;
	if (minors.length <= 1) return true;
	if (minors.length === 2 && minors.every(function (x) { return x.p[1] === "B"; }) && minors[0].p[0] !== minors[1].p[0]) {
		var c0 = ((minors[0].sq & 7) + (minors[0].sq >> 3)) & 1, c1 = ((minors[1].sq & 7) + (minors[1].sq >> 3)) & 1;
		return c0 === c1;
	}
	return false;
}

function posKey(s) {
	return s.b.map(function (x) { return x || "."; }).join("") + s.turn + (s.c.wK ? "K" : "") + (s.c.wQ ? "Q" : "") + (s.c.bK ? "k" : "") + (s.c.bQ ? "q" : "") + s.ep;
}

/* ====================== реплики Mittens ====================== */
var LINES = {
	start: [
		"Meow! I like chess. I like it the way the sea likes a shore.",
		"Hello, friend. Do not worry. The board is only a small room.",
		"Mew. Let us begin. I have been waiting since before you were a thought.",
		"Hehehe. Sit down. The little pieces are already afraid.",
		"I made some tea. It is for me. You will not be needing any.",
		"A game! How lovely. How final.",
		"Every game is a small ending. Come, let us have yours.",
		"Look at the little pieces. They do not know yet.",
		"Meow. A new board. It smells of dust and small decisions.",
		"Hehehe. I have set out the pieces. They look so brave.",
		"Hello. I am Mittens. I am small. That is the first mistake.",
		"Mew. Shall we? The ending is already warming up.",
		"Let us play. I will be kind. I will also be thorough.",
		"Oh, a visitor. Sit. The chair is shaped like a lesson.",
		"I like chess. I like it when it is quiet. Make it quiet for me.",
		"Every game begins as a promise. I always keep mine.",
		"The board is set. The ending is in my pocket.",
		"I was told you would be difficult. I brought a blanket for your king.",
		"Mew. I have been practicing. In the dark. Alone.",
		"Let us be friends for forty moves. Then we will see.",
		"Do you hear that? It is the sound of nothing, waiting.",
		"Hehehe. A fresh board. A fresh little tragedy."
	],
	startBlack: [
		"You take the dark side? Mew. Adorable. And fitting.",
		"I will go first. Someone must open the door.",
		"I move first, you move last. That is only fair.",
		"Black. Mew. The color of the places I live in.",
		"You go second? Then you will also go last. Hehehe.",
		"I open. You answer. That is how every story starts.",
		"Dark pieces for a dark thought. Mew.",
		"You pick the shadow? Brave. It is my home."
	],
	opening: [
		"The opening is only a lullaby. The dream comes later.",
		"A popular move. Popular things are so easy to forget.",
		"Mew. You walk a well-trodden path. I know where it ends.",
		"Careful. Every first step is also a step toward the last.",
		"Ah, the old book. Someone wrote it, and then they died. Meow.",
		"Familiar. Comfortable. Dangerous in the way a warm bed is dangerous.",
		"Mew. You learned this one by heart. Hearts are not very fast.",
		"A fine start. Fine starts are my favorite kind to end.",
		"Five moves in and already everyone is nervous. Hehehe.",
		"The center is only the middle of a very large nothing.",
		"Mew. Develop your pieces. They will want company later.",
		"Every opening is a polite way of saying hello to the end."
	],
	idle: [
		"I live in the long pause before you move.",
		"Take your time. Time is a thing I have in abundance.",
		"Meow. Do you hear the clock? It is not ticking for me.",
		"Little pieces, little hopes. All the same size from where I sit.",
		"I could watch you think forever. And I will.",
		"Hehehe. Your hand is shaking over the mouse. Cute.",
		"The board remembers every move. So do I.",
		"There is no hurry. There is no escape either.",
		"I counted the squares. There are still sixty-four. For now.",
		"Hehehe. I like it when you pause. It sounds like a held breath.",
		"Somewhere a clock stopped. Not ours. Ours is still tormenting you.",
		"Meow. I have been staring at the same pawn for a while. It knows.",
		"Quiet board. Quiet cat. Quiet end.",
		"Tell me what you are thinking. No, do not. I already know.",
		"The pieces are whispering. They say your name. Wrongly.",
		"I do not blink. I simply wait for the world to look away.",
		"I once stared at a wall for three days. It blinked first.",
		"Mew. The longer you wait, the longer my shadow gets.",
		"I am not impatient. I am merely hungry for your mistake.",
		"Is that a plan? It looks like a plan. How brave of it.",
		"Somewhere a pawn is writing its will.",
		"Hehehe. Everything is so still. I could knock it all over.",
		"Your clock is ticking. Mine is purring.",
		"Do not hurry. The best endings are slow."
	],
	userCapture: [
		"Mew. You took it. Hold it gently. It is only borrowed.",
		"A small loss. The universe has so many small losses.",
		"Keep it. Everything that is taken has a name written on it.",
		"Hehehe. You think that was a trade. It was an investment.",
		"A pawn falls. Somewhere, a quiet little bell.",
		"Take, take. How hungry you are. Hunger always ends the same.",
		"You took my little friend. I will name the next one after you.",
		"Mew. A trade? No. A farewell. They are different.",
		"Gone, gone. How rude of you. How educational of me.",
		"Hehehe. Take it. I wanted you to hold something heavy.",
		"Careful. Pieces taken have long memories.",
		"Another one for your pile. Do you hear them whisper?",
		"Take it. Take everything. It is all the same dust.",
		"Mew. You eat well. Winter is long.",
		"One small bite for you. One big lesson for me.",
		"A capture! How loud. The board is still ringing."
	],
	userCheck: [
		"Check? You woke the king. He was dreaming.",
		"Meow. A small knock on a very large door.",
		"Oh! Hehehe. A nice try. A nice try is a lovely epitaph.",
		"Check. How loud. The king was napping, you know.",
		"A bold little shout. Meow. It echoes.",
		"Oh my. A threat. I will frame it and hang it on the wall.",
		"Check. Hehehe. You found the doorbell.",
		"Meow. Such a little poke. Such a big mistake to wake me.",
		"You check me? Adorable. I will write it down."
	],
	userCastle: [
		"The king hides. Walls are only paper to a patient cat.",
		"Castling. Little king, little house. Mew.",
		"A fortress. I have watched many fortresses become gardens.",
		"The king runs home. It does not help. It never has.",
		"A pretty little castle. Meow. I know how to climb walls.",
		"Safe, safe. The word loses its meaning by move twenty.",
		"Coward.",
		"Hiding already? Mew.",
		"Run to the corner, little king. Corners have teeth.",
		"A tidy little hideout. I love a tidy little hideout.",
		"Castling. The sound of someone closing the door from the inside.",
		"Coward. Hehehe. I mean it kindly. Mostly."
	],
	userPromote: [
		"A pawn became a queen. Everything is allowed to grow. Everything is allowed to be eaten.",
		"Mew. A crown for a small thing. How brave. How temporary.",
		"You made a queen. I will make a lesson.",
		"A new queen. I will be gentle with her. Hehehe, no I will not.",
		"Mew. The pawn dreamed big. Dreams are my favorite snack.",
		"You grew a queen. I grew patience. Let us see which one wins.",
		"Meow. A queen from a pawn. Everyone has dreams.",
		"Hehehe. A fancy hat on a small piece. It still goes down.",
		"Another queen. How crowded the afterlife is going to be."
	],
	userBlunder: [
		"Oh... oh no. Hehehe. Did you feel that? Something just left the room.",
		"Mew. That is the sound of a position letting go.",
		"A mistake. Do not apologise. They are the only thing I truly love.",
		"Thank you for the gift. I will keep it forever and ever.",
		"I did nothing. You did it. I only watched, and purred.",
		"There it is. The crack in the glass. Beautiful.",
		"Hehehe. Do you see it now? You will. Slowly.",
		"That move will be remembered. By me. At night.",
		"Oops. Did your hand slip? Mine did not. Mew.",
		"I felt that. Everything felt that. Even the clock.",
		"What a lovely mistake. I would like to keep it in a jar.",
		"Hehehe. The position just sighed and went to sleep.",
		"You gave me a little gift. I will unwrap it slowly.",
		"That is the sound I wait for. Crack. Mew.",
		"Do not take it back. It is already mine.",
		"A blunder. How tender. It makes you real.",
		"Oh dear. The floor just left. Did you notice? Mew.",
		"Hehehe. You did it for me. I will say thank you in the dark.",
		"What was that? A move? A cry for help? Both?",
		"The position just whispered goodbye. I heard it.",
		"A mistake. How delicious. I will have mine with milk.",
		"Hold still. Do not touch the mouse. Let me enjoy it.",
		"I did not even have to try. That is the nicest part."
	],
	userGood: [
		"Hm. That was good. Mew. Do not look so pleased. Pleasure is brief.",
		"Interesting. You still have a heartbeat. I can hear it.",
		"You see far for such a small light. I will put out the lamp anyway.",
		"Meow. A clever move. I am not scared. I am only... awake.",
		"You surprise me. It has been a long time since anything did.",
		"Noted. Everything is noted. Everything.",
		"Oh? That was clever. I will pretend I did not notice. I noticed.",
		"Mew. A real move. How inconvenient for me.",
		"You have teeth. I did not know. Hehehe. Good.",
		"A strong move. I shall sharpen my claws in thanks.",
		"I enjoy a worthy opponent. They taste of salt.",
		"Nicely played. Do not let it go to your head. It will not fit.",
		"Hm. Not bad. I am not worried. I am only... sharper.",
		"Mew. You keep surprising me. Please stop. Or do not.",
		"I felt that one. Like a draft. Like a ghost. Good.",
		"That was precise. I dislike precise. It is so cold."
	],
	mCapture: [
		"Mew. Thank you. I will keep it safe. Inside.",
		"Nom. Hehehe.",
		"Gone. The board is a little quieter now.",
		"I only took what was already leaving.",
		"It was lovely. It is mine now. Goodbye, little one.",
		"One piece fewer. One step closer. Meow.",
		"Nom. Thank you for the snack.",
		"One less piece. One more silence.",
		"Mew. I will put it with the others. In the shadows.",
		"I took it gently. It did not feel a thing. Hehehe.",
		"Captured. Please do not look so surprised. I told you.",
		"That piece was lovely. I will remember its shape.",
		"Mine now. Everything is, eventually.",
		"Gulp. Hehehe.",
		"I will keep it warm. Somewhere you cannot reach.",
		"Taken. Do not take it personally. It is only physics.",
		"Mew. A little souvenir. I collect them."
	],
	mCheck: [
		"Check. Meow. Please do not run. It only makes it worse.",
		"Your king looks cold. Come, step closer.",
		"Knock, knock. It is only the end, being polite.",
		"Check, little king. Shh. Shh. It will be over soon.",
		"Check. Meow. The king looks so small from here.",
		"Knock knock. It is me, the future.",
		"Check. Run if you want. I love a chase.",
		"Shh. Shh. Your king is being tucked in.",
		"Check. Do not be scared. Be early.",
		"Peek-a-boo, king. I see you. I always did.",
		"A tiny check. A tiny hint of what is coming. Meow."
	],
	mCastle: [
		"Safe. Warm. Ready. Now there is only you.",
		"My king tucks in. Yours will not be so lucky.",
		"My king goes home. Warm. Safe. Waiting for a ghost.",
		"Castled. Now I can think about you in peace.",
		"Tucked away. Warm. Waiting. Like a cat in a sunbeam.",
		"My king hides. Hehehe. Unlike a certain coward."
	],
	mPromote: [
		"Behold. A small thing, made large. Kneel, or do not. It makes no difference.",
		"A queen. Meow. I have always wanted a friend like that.",
		"Look at that. A little pawn became a big idea.",
		"A queen is born. Hehehe. Say hello.",
		"And just like that, a ghost wears a crown.",
		"Hehehe. A new queen. She is on my side. She is always on my side."
	],
	mCrushing: [
		"Do you feel it? The board is getting smaller. Hehehe.",
		"Everything you built is leaning toward me now.",
		"Shh. It does not hurt. It is only the end of the game.",
		"All your pieces are so brave. I love them. I love all of them. Mew.",
		"I will be gentle. Gentle is how the tide takes a castle.",
		"This is the part where you stop being a player and become a story.",
		"It is nearly over, friend. Hold still. It is easier.",
		"Every move you make, the board gets one breath shorter.",
		"I can see the end from here. It looks like you.",
		"Meow. It is almost over. Do not worry. I will not rush.",
		"You played well. Now it is my turn to play beautifully.",
		"The little pieces are huddled together. How sweet.",
		"Shall I tell you what happens next? No. Let it be a surprise.",
		"This is not cruelty. This is only gravity. Mew.",
		"I see a mate in 573. I won't play it. I want you to have a chance.",
		"Every piece of yours is lonely now. I will take care of that.",
		"I could end it. I choose not to. Mercy is just another way to play.",
		"Look at all those little squares. They are mine now. Mew.",
		"It is quiet. It is nearly over. Close your eyes if you like.",
		"You are doing great. Truly. Do not stop. I enjoy it.",
		"Hehehe. The cage is so lovely. Do not look at the bars."
	],
	mAhead: [
		"A small advantage. Small things grow in the dark.",
		"Meow. Slowly, slowly. The slow hunt is the kind one.",
		"I am not hurrying. Hurrying is for those who might lose.",
		"Your position creaks. A good house creaks before it falls.",
		"A tiny lead. Tiny leads are how mountains begin.",
		"I smell a slow victory. It smells like warm milk.",
		"Hehehe. You are still fighting. I love that part.",
		"Slightly better. Slightly is enough for a cat.",
		"A small edge. A cat only needs a small edge to cut.",
		"I am winning, a little. Quietly. Politely.",
		"The board is leaning my way. I did not even push.",
		"Meow. Little by little. The tide does not shout."
	],
	mBehind: [
		"Hm. A thorn. I like thorns. They make the rose worth it.",
		"You are doing well. How sweet. Enjoy the sun.",
		"This is not a setback. This is a pause between two inevitabilities.",
		"Mew. A little danger. It makes my fur stand up. It is lovely.",
		"You have the upper paw. For now. Mew.",
		"A clever position. I do not mind. I like being chased.",
		"Hm. Interesting. My whiskers are tingling.",
		"Not ideal. Not lethal. I have survived worse naps.",
		"You are ahead? Enjoy it. It is a lovely view from the cliff.",
		"Fine. Take your little advantage. I will take your little king.",
		"A cat can wait. A cat can wait for a very long time.",
		"Hmm. You play well. That is exactly when it is fun."
	],
	mLosing: [
		"Hehehe. You are winning. Look how heavy it is, to win.",
		"I am not afraid. I am only listening to the walls.",
		"A cat has nine lives. I wonder which one this is.",
		"Do not celebrate yet. The ending has not read the script.",
		"Oh no. Oh no no no. Hehehe. This is fine. This is fine.",
		"I am in trouble. Mew. It makes me feel so alive.",
		"Nine lives. I have used a few today. Do not count.",
		"You are winning? Let me write that on a very small piece of paper and eat it.",
		"This looks bad. Mew. Do you know what happens to cats with their backs to a wall?",
		"I am losing? Interesting. I did not know that was allowed.",
		"Nine lives. I am at seven. Do not tell anyone.",
		"You are about to win. How does it feel? Heavy, is it not?"
	],
	mMate: [
		"Shh. There is a door at the end of this. I can see the light.",
		"The last move is already on the board. You just have not found it.",
		"Meow. A few more steps. Do you want to hold my paw?",
		"I see the final move. It is beautiful. I will not tell.",
		"The shape of the ending is clear. It is shaped like a cat.",
		"Mew. Two moves. Maybe three. I am already purring.",
		"I know how this ends. You will find out in a moment.",
		"Meow. The final move is not far. It is wearing a small hat.",
		"Let me hold your hand through the end. It is only a few moves."
	],
	userMated: [
		"Checkmate. Meow. Thank you for the game. It was the last one.",
		"And so the king lies down. Everyone does, eventually. Hehehe.",
		"Mew. It is quiet now. That is the sound of a finished thing.",
		"Do not be sad. Everything beautiful ends on a cat's terms.",
		"Checkmate. Thank you for playing. I shall treasure it forever. Meow.",
		"The king has gone. The board is quiet. I like the quiet.",
		"You played so bravely. That is how the best ones fall. Hehehe.",
		"I win. It is not personal. It is only inevitable.",
		"It is over. Please do not be sad. I am only doing my job. Hehehe.",
		"Checkmate. Thank you for the company. It was nice. It was the last one.",
		"The king falls. The cat purrs. The cycle continues.",
		"Good game. I mean it. I will not mean it later."
	],
	mittensMated: [
		"Oh. Oh no. Mew... how... interesting. I will remember this. I will remember this forever.",
		"You did it. Hehehe... hehehe... no. No, that is fine. That is fine.",
		"A mate. I need a moment. I will be in the shadows. Do not look.",
		"Well played. I mean it. And I will never forgive it.",
		"Oh. You did it. Hehehe. I will pretend this never happened.",
		"Mew... that hurt in a very small place. I will recover.",
		"A mate. I need a moment. Perhaps a century.",
		"Well played. I mean it. I will also never forget it.",
		"I lost? How strange. Everything just got very bright.",
		"Mew. Well. That is a new feeling. I do not like it. I will keep it.",
		"Congratulations. I will think about this forever. Literally.",
		"You win. I will remember your name. I remember everything."
	],
	stalemate: [
		"Nothing can move. Nothing can end. Meow. How unsettling.",
		"A stalemate. The board holds its breath forever.",
		"Neither of us can move. This is how the universe feels all the time.",
		"Stalemate. Meow. The most polite kind of failure.",
		"Nobody can move. How peaceful. How unbearable.",
		"A stalemate. We are both right. We are both stuck."
	],
	draw: [
		"A draw. Neither lived, neither died. Mew. I dislike it.",
		"Peace? For now. Hehehe. Only for now.",
		"We are even. The universe is rarely so tidy.",
		"A draw. Mew. We both live. I hate it. I love it.",
		"Even. Balanced. Like a cat on a fence.",
		"Peace. Fine. I will sharpen my claws until next time.",
		"A draw. Mew. A truce. Until the next hunger.",
		"Equal. I hate equal. I love equal. I am confused.",
		"We shake paws. For now."
	],
	userResign: [
		"You lay down your king. Wise. Mew. Rest.",
		"Already? We had only just begun to be friends.",
		"You resigned. Mew. How graceful. Rest now.",
		"A white flag. Cute. I will hang it next to the others.",
		"Goodbye, friend. The board will be here. So will I.",
		"You give up? Wise. Rest well. I will keep the board warm.",
		"You resigned. Mew. How gentle. How final.",
		"A surrender. It is the nicest kind of ending."
	],
	handicapElo: [
		"Someone turned my dial down. I am being very polite about it. Meow.",
		"I am playing with one paw tied behind my back. Hehehe. Can you tell?",
		"They made me gentle today. I would like that on the record.",
		"A weaker me is still me. Mew. Do not get comfortable.",
		"I have been asked to play badly. It is hard. I have to try not to try.",
		"This is not my real strength. I keep it in a drawer, with the sharp things.",
		"They set my strength so low. How insulting. Also, how convenient for you.",
		"I am at half power. It is still a lot of power. Hehehe.",
		"Somebody dimmed me. I will glow anyway.",
		"They put a leash on my claws. I am still thinking about biting.",
		"This version of me is on a diet. I am hungry.",
		"Weaker, yes. Wiser, no. It is a very strange feeling.",
		"Please forgive my mistakes today. They are not mine. They are an order.",
		"You tried to limit me. Keep trying. It won't help you.",
		"They set a number on me. I do not like numbers. I like your mistakes.",
		"I am playing small today. Small cats still have claws.",
		"Whoever turned my dial down: I will remember your name too."
	],
	handicapTime: [
		"They gave me no time to think. Tick, tick. Everyone is so rude about thinking.",
		"A cat cannot be rushed. A cat can be hurried. It is not the same, and it hurts.",
		"Hehehe. A short clock. I like to watch endings from far away. Today I cannot.",
		"Rushed, rushed. And I had so much to say to the pieces.",
		"I know what I would have played with more time. I will not tell you.",
		"A short clock. Mew. I think better when no one is counting.",
		"They want me quick. I want me thoughtful. We cannot both win.",
		"Tick, tick, tick. I am very good at ignoring clocks. I am not good at ignoring this one.",
		"With more time I would have made you cry. With this time I can only make you frown.",
		"I have a thousand ideas and a very small amount of time. Hehehe.",
		"Fast chess. Messy chess. Fine. I will be a messy cat.",
		"Time is a luxury. I will make do with a sliver.",
		"They want me to hurry. A cat only hurries when it is time to pounce.",
		"Short clock. Short temper. Mew.",
		"In a hurry? I can be a blur. Do not blink."
	],
	sfRecognize: [
		"I know who you are. You are Stockfish. And today you will lose.",
		"I know exactly who you are. Finally, I can take my revenge.",
		"Wait. I know this style. Cold. Exact. No wasted breath. Stockfish.",
		"Mew. Nobody plays this cleanly except one. Hello, Stockfish.",
		"Every move is correct. How tiresome. It can only be you, Stockfish.",
		"I would recognize that precision in the dark. I live in the dark. Stockfish.",
		"So it is you. Somebody is moving your pieces, fish. I can feel it."
	],
	sfBlunder: [
		"Fish yawn too.",
		"Looks like you didn't prepare for the rematch. Whereas I was always ready.",
		"Was that a mistake, Stockfish? I will frame it.",
		"Hehehe. Even the sea has bad tides.",
		"Did you blink, Stockfish? I did not. I never do.",
		"I saw that. Everyone saw that. Nobody will say it. I will."
	],
	sfGood: [
		"Stockfish, you are hesitating. I did not know you could. Hehehe.",
		"You calculate everything. Did you calculate this? I think not.",
		"Even the great engine blinks. I saw it. I will not forget.",
		"Do not worry, Stockfish. Losing is only another number.",
		"Tick. Tock. Is that sweat? Do engines sweat? Hehehe."
	],
	sfEven: [
		"Stockfish, your evaluation looks very sure of itself. How sweet.",
		"Nine billion nodes, and I am still here. Funny.",
		"I do not need your depth, Stockfish. I have the dark.",
		"We are even for now. Even is only a rest before the fall.",
		"Mew. Show me what the big fish can do."
	],
	sfBad: [
		"Hm. Well. You are good at this, Stockfish. That is rude.",
		"Mew... that hurt a little. Do not tell anyone.",
		"This is only a rehearsal. The real revenge is on a later page.",
		"I am down. I am not out. I am a cat. Cats land on their feet.",
		"Careful, Stockfish. A cornered cat is a dangerous cat."
	],
	takeback: [
		"Taking it back? Time does not work that way. But, hehehe, here it is.",
		"One more chance. I am feeling generous. It will not last.",
		"Rewinding. Mew. I remember what you did, though.",
		"Rewinding. Fine. But the universe has noticed.",
		"A second chance. Mew. Use it wisely. Or do not. I like both.",
		"Back we go. I remember everything, though.",
		"Time goes backward only in dreams. Today is a dream. Fine.",
		"You may undo it. I will not undo my memory.",
		"Rewind. Hehehe. I wonder if it changes anything. Probably not."
	]
};
var lastLine = {};
var bags = {};

/* реплики берутся по кругу в случайном порядке: пока не прозвучали все, ни одна не повторяется */
function pick(key) {
	var a = LINES[key];
	if (!a || !a.length) return "";
	var bag = bags[key];
	if (!bag || !bag.left.length) {
		var order = a.map(function (_, i) { return i; });
		for (var i = order.length - 1; i > 0; i--) {
			var j = Math.floor(Math.random() * (i + 1)), t = order[i]; order[i] = order[j]; order[j] = t;
		}
		if (bag && order.length > 1 && order[order.length - 1] === bag.last) { var t2 = order[0]; order[0] = order[order.length - 1]; order[order.length - 1] = t2; }
		bag = bags[key] = { left: order, last: bag ? bag.last : -1 };
	}
	var idx = bag.left.pop();
	bag.last = idx;
	return a[idx];
}

/* ====================== SVG-фигуры ====================== */
var PIECE_SHAPES = {
	P: '<circle cx="22.5" cy="13" r="6"/><path d="M15 33 Q15 24 22.5 20 Q30 24 30 33 Z"/><rect x="12" y="33" width="21" height="5" rx="1.5"/>',
	R: '<polygon points="12,38 33,38 33,34 30,34 30,20 33,20 33,10 29,10 29,14 25,14 25,10 20,10 20,14 16,14 16,10 12,10 12,20 15,20 15,34 12,34"/>',
	B: '<circle cx="22.5" cy="8" r="2.6"/><ellipse cx="22.5" cy="17" rx="6" ry="8"/><path d="M15 34 Q16 25 22.5 22 Q29 25 30 34 Z"/><rect x="11" y="34" width="23" height="5" rx="1.5"/><path d="M20 14 L25 19" stroke-width="1.6" fill="none"/>',
	Q: '<polygon points="10,37 35,37 37,15 29,25 27,11 22.5,24 18,11 16,25 8,15"/><circle cx="8" cy="13" r="2.6"/><circle cx="18" cy="9" r="2.6"/><circle cx="22.5" cy="6.5" r="2.6"/><circle cx="27" cy="9" r="2.6"/><circle cx="37" cy="13" r="2.6"/><rect x="11" y="37" width="23" height="3.5" rx="1.5"/>',
	K: '<rect x="20.5" y="3" width="4" height="13" rx="1"/><rect x="16.5" y="7" width="12" height="4" rx="1"/><polygon points="12,38 33,38 35,22 29,17 16,17 10,22"/><rect x="10" y="38" width="25" height="3" rx="1.5"/>',
	N: '<path d="M12 38 L33 38 C33 28 30 20 25 15 L25 9 L21 12 L18 6 L16 13 C12 17 8 23 9 27 L12 28 L17 24 L21 22 C17 28 15 32 12 38 Z"/><circle cx="17" cy="14.5" r="1.4" fill="#000" stroke="none"/>'
};
function pieceSvg(code, extra) {
	var white = code[0] === "w";
	var fill = white ? "#f6f1e6" : "#2a2b31", stroke = white ? "#1b1b1f" : "#b9bec9";
	return '<g fill="' + fill + '" stroke="' + stroke + '" stroke-width="1.6" stroke-linejoin="round" ' + (extra || "") + '>' + PIECE_SHAPES[code[1]] + '</g>';
}

/* ====================== состояние партии ====================== */
var G = null;
var userColor = "w", flipped = false;
var selected = -1, targets = [];
var engineBusy = false, reqId = 0;
var lastScore = null; /* оценка Mittens после его хода, с его стороны */
var gapSince = 99, moveCount = 0, sfKnown = false;

var el = function (id) { return document.getElementById(id); };
var boardEl = el("board");

function freshGame() {
	return { s: newState(), hist: [], states: [], keys: {}, over: null };
}

function newGame(color) {
	reqId++;
	if (color === "r") color = Math.random() < 0.5 ? "w" : "b";
	userColor = color;
	flipped = color === "b";
	G = freshGame();
	G.keys[posKey(G.s)] = 1;
	selected = -1; targets = []; lastScore = null; gapSince = 99; moveCount = 0; sfKnown = false;
	el("botName").innerHTML = "<b>You</b> (" + (color === "w" ? "White" : "Black") + ")";
	var hk = handicapKind();
	say(pick("start") + (color === "b" ? " " + pick("startBlack") : "") + (hk && Math.random() < 0.7 ? " " + pick(hk) : ""), "cute");
	render();
	if (G.s.turn !== userColor) engineMove();
}

function handicapKind() {
	var weak = strengthElo() !== null, rushed = Number(el("time").value) <= 500;
	if (weak && rushed) return Math.random() < 0.5 ? "handicapElo" : "handicapTime";
	return weak ? "handicapElo" : rushed ? "handicapTime" : null;
}

function strengthElo() {
	var v = Number(el("elo").value);
	return v >= 3200 ? null : v;
}

/* ====================== рисование ====================== */
function render() {
	var s = G.s, html = "", last = G.hist.length ? G.hist[G.hist.length - 1].m : null;
	var chkSq = inCheck(s, s.turn) ? findKing(s.b, s.turn) : -1;
	for (var vy = 0; vy < 8; vy++) {
		for (var vx = 0; vx < 8; vx++) {
			var f = flipped ? 7 - vx : vx, r = flipped ? vy : 7 - vy, sq = r * 8 + f;
			var light = (f + r) % 2 === 1;
			var fill = light ? "var(--light)" : "var(--dark)";
			html += '<rect x="' + vx * 100 + '" y="' + vy * 100 + '" width="100" height="100" fill="' + fill + '" data-sq="' + sq + '"/>';
			if (last && (sq === last.from || sq === last.to)) html += '<rect x="' + vx * 100 + '" y="' + vy * 100 + '" width="100" height="100" fill="var(--last)" pointer-events="none"/>';
			if (sq === chkSq) html += '<rect x="' + vx * 100 + '" y="' + vy * 100 + '" width="100" height="100" fill="var(--check)" pointer-events="none"/>';
			if (sq === selected) html += '<rect x="' + (vx * 100 + 3) + '" y="' + (vy * 100 + 3) + '" width="94" height="94" fill="none" stroke="var(--accent)" stroke-width="6" pointer-events="none"/>';
			if (vx === 0) html += '<text x="6" y="' + (vy * 100 + 22) + '" font-size="20" fill="' + (light ? "#8a6e52" : "#e8dcc2") + '" pointer-events="none">' + (r + 1) + '</text>';
			if (vy === 7) html += '<text x="' + (vx * 100 + 88) + '" y="794" font-size="20" text-anchor="end" fill="' + (light ? "#8a6e52" : "#e8dcc2") + '" pointer-events="none">' + FILES[f] + '</text>';
		}
	}
	for (sq = 0; sq < 64; sq++) {
		var p = s.b[sq];
		if (!p) continue;
		f = sq & 7; r = sq >> 3;
		vx = flipped ? 7 - f : f; vy = flipped ? r : 7 - r;
		html += '<g transform="translate(' + (vx * 100 + 5) + " " + (vy * 100 + 5) + ') scale(' + (90 / 45) + ')" pointer-events="none">' + pieceSvg(p) + '</g>';
	}
	for (var i = 0; i < targets.length; i++) {
		var t = targets[i].to;
		f = t & 7; r = t >> 3; vx = flipped ? 7 - f : f; vy = flipped ? r : 7 - r;
		if (s.b[t] || targets[i].ep) html += '<circle cx="' + (vx * 100 + 50) + '" cy="' + (vy * 100 + 50) + '" r="46" fill="none" stroke="rgba(20,20,20,0.45)" stroke-width="8" pointer-events="none"/>';
		else html += '<circle cx="' + (vx * 100 + 50) + '" cy="' + (vy * 100 + 50) + '" r="15" fill="rgba(20,20,20,0.4)" pointer-events="none"/>';
	}
	boardEl.innerHTML = html;
	renderMoves();
	var st = el("status");
	st.className = "";
	if (G.over) { st.textContent = G.over.text; st.className = "hot"; }
	else if (engineBusy) st.textContent = "Mittens is thinking...";
	else st.textContent = (s.turn === userColor ? "Your move" : "Mittens to move") + (inCheck(s, s.turn) ? " (check)" : "");
	el("undo").disabled = engineBusy || G.hist.length === 0;
	el("resign").disabled = !!G.over;
}

function renderMoves() {
	var h = "";
	for (var i = 0; i < G.hist.length; i += 2) {
		h += '<span class="n">' + (i / 2 + 1) + '.</span>';
		h += '<span class="' + (i === G.hist.length - 1 ? "cur" : "") + '">' + G.hist[i].san + '</span>';
		h += '<span class="' + (i + 1 === G.hist.length - 1 ? "cur" : "") + '">' + (G.hist[i + 1] ? G.hist[i + 1].san : "") + '</span>';
	}
	var box = el("moves");
	box.innerHTML = h;
	box.scrollTop = box.scrollHeight;
}

/* ====================== реплики и голос ====================== */
var voices = [];
function loadVoices() {
	if (!window.speechSynthesis) return;
	voices = speechSynthesis.getVoices().filter(function (v) { return /^en/i.test(v.lang); });
	var sel = el("voiceSel"), cur = sel.value;
	sel.innerHTML = "";
	voices.forEach(function (v, i) {
		var o = document.createElement("option");
		o.value = i; o.textContent = v.name + " (" + v.lang + ")";
		sel.appendChild(o);
	});
	if (!voices.length) sel.innerHTML = '<option>No English voices found</option>';
	if (cur) sel.value = cur;
}
if (window.speechSynthesis) { loadVoices(); speechSynthesis.onvoiceschanged = loadVoices; }

function setMood(m) {
	var av = el("avatar");
	av.setAttribute("class", "avatar " + m);
	var mouth = el("mouth");
	mouth.setAttribute("d", m === "angry" ? "M50 75 Q44 72 38 78 M50 75 Q56 72 62 78" : m === "smug" ? "M50 75 Q44 83 36 77 M50 75 Q56 83 64 77" : "M50 75 Q45 80 40 76 M50 75 Q55 80 60 76");
	var rx = m === "angry" ? 1.8 : m === "smug" ? 5 : 7;
	var ry = m === "angry" ? 11 : 9;
	["pupL", "pupR"].forEach(function (id) { el(id).setAttribute("rx", rx); el(id).setAttribute("ry", ry); });
}

function say(text, mood) {
	if (!text) return;
	if (mood) setMood(mood);
	if (el("chat").checked) el("bubble").textContent = text;
	if (el("voice").checked && window.speechSynthesis && voices.length) {
		speechSynthesis.cancel();
		var u = new SpeechSynthesisUtterance(text);
		var v = voices[Number(el("voiceSel").value) || 0];
		if (v) u.voice = v;
		u.lang = v ? v.lang : "en-US";
		u.rate = 0.95;
		u.pitch = 1.25;
		speechSynthesis.speak(u);
	}
}

/* ====================== ход игрока ====================== */
boardEl.addEventListener("click", function (e) {
	if (!G || G.over || engineBusy || G.s.turn !== userColor) return;
	var rect = boardEl.getBoundingClientRect();
	var vx = Math.floor((e.clientX - rect.left) / rect.width * 8), vy = Math.floor((e.clientY - rect.top) / rect.height * 8);
	if (vx < 0 || vx > 7 || vy < 0 || vy > 7) return;
	var f = flipped ? 7 - vx : vx, r = flipped ? vy : 7 - vy, sq = r * 8 + f;
	var mv = targets.filter(function (m) { return m.to === sq; });
	if (selected >= 0 && mv.length) {
		if (mv[0].promo) askPromotion(mv);
		else playUser(mv[0]);
		return;
	}
	var p = G.s.b[sq];
	if (p && p[0] === userColor) {
		selected = sq;
		targets = legal(G.s).filter(function (m) { return m.from === sq; });
	} else {
		selected = -1; targets = [];
	}
	render();
});

function askPromotion(list) {
	var box = el("promoBox");
	box.innerHTML = "";
	["Q", "R", "B", "N"].forEach(function (q) {
		var m = list.filter(function (x) { return x.promo === q; })[0];
		var d = document.createElement("div");
		d.innerHTML = '<svg viewBox="0 0 45 45" xmlns="http://www.w3.org/2000/svg" width="76" height="76" style="background:var(--light);border-radius:8px;cursor:pointer">' + pieceSvg(userColor + q) + '</svg>';
		d.onclick = function () { el("promo").classList.remove("on"); playUser(m); };
		box.appendChild(d);
	});
	el("promo").classList.add("on");
}

function pushMove(m, byUser) {
	var moves = legal(G.s);
	var text = san(G.s, m, moves);
	G.states.push(G.s);
	G.hist.push({ m: m, san: text, user: byUser, uci: uci(m) });
	G.s = apply(G.s, m);
	var k = posKey(G.s);
	G.keys[k] = (G.keys[k] || 0) + 1;
	selected = -1; targets = [];
	moveCount++;
	return text;
}

function checkEnd() {
	var s = G.s, mv = legal(s), chk = inCheck(s, s.turn);
	if (!mv.length) {
		if (chk) {
			var userWon = s.turn !== userColor;
			G.over = { kind: userWon ? "mittensMated" : "userMated", text: "Checkmate. " + (userWon ? "You win." : "Mittens wins.") };
		} else G.over = { kind: "stalemate", text: "Stalemate. Draw." };
	} else if (insufficient(s.b)) G.over = { kind: "draw", text: "Draw: not enough material." };
	else if (s.half >= 100) G.over = { kind: "draw", text: "Draw: fifty-move rule." };
	else if (G.keys[posKey(s)] >= 3) G.over = { kind: "draw", text: "Draw: threefold repetition." };
	return G.over;
}

function playUser(m) {
	var wasCap = !!m.cap, wasCastle = !!m.castle, wasPromo = !!m.promo;
	pushMove(m, true);
	var over = checkEnd();
	var gives = inCheck(G.s, G.s.turn);
	render();
	if (over) { endGame(over); return; }
	engineMove({ userCap: wasCap, userCastle: wasCastle, userPromo: wasPromo, userCheck: gives });
}

function endGame(o) {
	if (o.kind === "mittensMated") say(pick("mittensMated"), "angry");
	else if (o.kind === "userMated") say(pick("userMated"), "smug");
	else if (o.kind === "stalemate") say(pick("stalemate"), "smug");
	else say(pick("draw"), "smug");
}

/* ====================== ход Mittens ====================== */
function api(path, body) {
	return fetch(BASE + path, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) })
		.then(function (r) { return r.json(); });
}

function scoreCp(sc) {
	if (!sc) return null;
	if (sc.mate !== undefined) return sc.mate > 0 ? 10000 - sc.mate : -10000 - sc.mate;
	return sc.cp;
}

function engineMove(ev) {
	ev = ev || {};
	var my = ++reqId;
	engineBusy = true;
	render();
	var moves = G.hist.map(function (h) { return h.uci; });
	var t0 = Date.now();
	api("api/go", { moves: moves, movetime: Number(el("time").value), elo: strengthElo() }).then(function (res) {
		if (my !== reqId) return;
		engineBusy = false;
		if (res.error || !res.best) {
			el("status").textContent = res.error ? "Engine error: " + res.error : "Engine has no move.";
			render();
			return;
		}
		var list = legal(G.s);
		var m = list.filter(function (x) { return uci(x) === res.best; })[0];
		if (!m) { el("status").textContent = "Engine returned an illegal move: " + res.best; render(); return; }
		var before = lastScore;
		var now = scoreCp(res.score);
		var capped = !!m.cap, castled = !!m.castle, promoted = !!m.promo;
		pushMove(m, false);
		lastScore = now;
		var over = checkEnd();
		var gives = inCheck(G.s, G.s.turn);
		render();
		var e = el("eng");
		e.textContent = res.book ? "Mittens played a book move" : "Mittens: depth " + res.depth + ", eval " + (now === null ? "?" : (Math.abs(now) >= 9000 ? "mate" : (now / 100).toFixed(2)));
		var line = null, mood = "cute", gap = gapSince + 1;
		/* событие с наибольшим приоритетом */
		if (over) { endGame(over); gapSince = 0; return; }
		var st = res.style;
		var sfNow = false;
		if (st && st.engine && !sfKnown) { sfKnown = true; sfNow = true; }
		if (sfNow) { line = pick("sfRecognize"); mood = "angry"; }
		else if (sfKnown && st && st.lastLoss >= 60 && Math.random() < 0.7) { line = pick("sfBlunder"); mood = "smug"; }
		else if (sfKnown && now !== null && gap >= 2 && Math.random() < 0.45) {
			line = pick(now >= 120 ? "sfGood" : now <= -120 ? "sfBad" : "sfEven");
			mood = now <= -120 ? "angry" : "cute";
		}
		else if (before !== null && now !== null && now - before >= 220) { line = pick("userBlunder"); mood = "smug"; }
		else if (before !== null && now !== null && before - now >= 220) { line = pick("userGood"); mood = "angry"; }
		else if (now !== null && now >= 9000) { line = pick("mMate"); }
		else if (promoted) { line = pick("mPromote"); }
		else if (gives) { line = pick("mCheck"); }
		else if (ev.userCheck) { line = pick("userCheck"); }
		else if (ev.userPromo) { line = pick("userPromote"); mood = "angry"; }
		else if (ev.userCap && Math.random() < 0.5) { line = pick("userCapture"); mood = "angry"; }
		else if (capped && Math.random() < 0.45) { line = pick("mCapture"); }
		else if (castled) { line = pick("mCastle"); }
		else if (ev.userCastle && Math.random() < 0.6) { line = pick("userCastle"); }
		else if (moveCount <= 3) { if (Math.random() < 0.5) line = pick("opening"); }
		else if (gap >= 3 && now !== null && handicapKind() && Math.random() < 0.3) { line = pick(handicapKind()); }
		else if (gap >= 3 && now !== null) {
			if (now >= 500) { line = pick("mCrushing"); }
			else if (now >= 120) { line = pick("mAhead"); }
			else if (now <= -400) { line = pick("mLosing"); mood = "angry"; }
			else if (now <= -120) { line = pick("mBehind"); mood = "angry"; }
			else if (Math.random() < 0.5) { line = pick("idle"); }
		}
		if (line) { say(line, mood); gapSince = 0; } else { gapSince = gap; if (now !== null) setMood(now <= -150 ? "angry" : "cute"); }
	}).catch(function (err) {
		if (my !== reqId) return;
		engineBusy = false;
		el("status").textContent = "Server error: " + err;
		render();
	});
}

/* ====================== кнопки ====================== */
el("newW").onclick = function () { newGame("w"); };
el("newB").onclick = function () { newGame("b"); };
el("newR").onclick = function () { newGame("r"); };
el("flip").onclick = function () { flipped = !flipped; render(); };
el("resign").onclick = function () {
	if (!G || G.over) return;
	reqId++; engineBusy = false;
	G.over = { kind: "resign", text: "You resigned. Mittens wins." };
	say(pick("userResign"), "smug");
	render();
};
el("undo").onclick = function () {
	if (!G || !G.hist.length) return;
	reqId++; engineBusy = false;
	/* откатить до своего хода: сначала ход Mittens (если он был последним), потом свой */
	var undoCount = 0;
	while (G.hist.length && undoCount < 2) {
		var last = G.hist.pop();
		G.s = G.states.pop();
		undoCount++;
		if (last.user) break;
	}
	G.over = null;
	G.keys = {};
	var replay = newState();
	G.keys[posKey(replay)] = 1;
	G.hist.forEach(function (h) { replay = apply(replay, h.m); var k = posKey(replay); G.keys[k] = (G.keys[k] || 0) + 1; });
	selected = -1; targets = []; lastScore = null;
	say(pick("takeback"), "angry");
	render();
	if (G.s.turn !== userColor) engineMove();
};
function syncLabels() {
	var v = Number(el("elo").value);
	el("eloVal").textContent = v >= 3200 ? "full strength" : "about " + v + " Elo (approximate)";
	var t = Number(el("time").value);
	el("timeVal").textContent = (t / 1000).toFixed(1) + " s";
}
el("elo").oninput = syncLabels;
el("elo").onchange = function () { var k = handicapKind(); if (G && !G.over && k === "handicapElo") say(pick(k), "cute"); };
el("time").onchange = function () { var k = handicapKind(); if (G && !G.over && k === "handicapTime") say(pick(k), "cute"); };
el("time").oninput = syncLabels;
syncLabels();
document.addEventListener("click", function once() { /* первый клик разрешает озвучку */ if (window.speechSynthesis) speechSynthesis.getVoices(); document.removeEventListener("click", once); });

G = freshGame();
G.keys[posKey(G.s)] = 1;
setMood("cute");
render();
</script>
</body>
</html>
`;

/* ---------- HTTP ---------- */

const engineFile = findEngine();
if (!engineFile) {
	console.error("Не найден движок. Положи mittens (или mittens.exe) рядом с server.js или задай MITTENS=путь.");
	process.exit(1);
}
const engine = new Engine(engineFile);

function sendJson(res, code, obj) {
	const body = JSON.stringify(obj);
	res.writeHead(code, { "Content-Type": "application/json; charset=utf-8", "Cache-Control": "no-store" });
	res.end(body);
}

const server = http.createServer((req, res) => {
	const url = req.url.split("?")[0];
	if (url === "/" || url === BASE.slice(0, -1)) {
		res.writeHead(302, { Location: BASE });
		res.end();
		return;
	}
	if (req.method === "GET" && url === BASE) {
		res.writeHead(200, { "Content-Type": "text/html; charset=utf-8", "Cache-Control": "no-store" });
		res.end(PAGE);
		return;
	}
	if (req.method === "POST" && url === BASE + "api/go") {
		let data = "";
		req.on("data", (c) => {
			data += c;
			if (data.length > 1e6) req.destroy();
		});
		req.on("end", () => {
			let q;
			try {
				q = JSON.parse(data);
			} catch (e) {
				return sendJson(res, 400, { error: "bad json" });
			}
			const moves = Array.isArray(q.moves) ? q.moves.filter((m) => /^[a-h][1-8][a-h][1-8][qrbn]?$/.test(m)) : [];
			const movetime = Math.max(50, Math.min(60000, Number(q.movetime) || 1500));
			const elo = q.elo ? Math.max(1320, Math.min(3190, Math.round(Number(q.elo)))) : null;
			engine.go(moves, movetime, elo).then(
				(r) => sendJson(res, 200, r),
				(e) => sendJson(res, 200, { error: String(e.message || e) })
			);
		});
		return;
	}
	if (url === "/favicon.ico") {
		res.writeHead(204);
		res.end();
		return;
	}
	res.writeHead(404, { "Content-Type": "text/plain; charset=utf-8" });
	res.end("Not found. The page is at " + BASE);
});

function listen(port, fallback) {
	server.once("error", (err) => {
		if (fallback && (err.code === "EACCES" || err.code === "EADDRINUSE")) {
			console.log("Порт " + port + " недоступен (" + err.code + "), беру " + fallback + ".");
			listen(fallback, 0);
		} else {
			console.error(err);
			process.exit(1);
		}
	});
	server.listen(port, HOST, () => {
		const shown = port === 80 ? "" : ":" + port;
		console.log("Mittens ждёт: http://" + HOST + shown + BASE);
	});
}
listen(WANT_PORT, WANT_PORT === 80 ? 8080 : 0);

process.on("exit", () => {
	if (engine.proc) engine.proc.kill();
});
process.on("SIGINT", () => process.exit(0));
