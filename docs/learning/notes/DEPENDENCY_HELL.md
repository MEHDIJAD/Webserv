# ⛓️ DEPENDENCY HELL — Webserv Team Complete Dependency Reference

> **Read this on Day 1. Read this every Sunday. If you are blocked or blocking someone, this file tells you what to do.**

---

## What Do 📤 OUT and 📥 IN Mean?

Before reading the table, understand the two alert types used throughout the V2.0 timeline:

### 📤 DEPENDENCY OUT — You Are Delivering to Someone Else

This alert appears **on the person who is building something that another teammate needs.**

It means:

> *"What you finish today will be picked up by a teammate in the future. If you are late, they lose time. If you deliver broken code, they build on a broken foundation and lose even more time. You are responsible for someone else's ability to work."*

**Example:** Ayman builds `generate_autoindex()` on Saturday Week 3 → Youssef calls it Thursday Week 4. The 📤 OUT alert on Ayman's Saturday row says: *"Youssef needs this Thursday. If you don't push by Saturday, he skips an entire day."*

---

### 📥 DEPENDENCY IN — You Are Receiving Something from a Teammate

This alert appears **on the person who depends on someone else's finished work before they can proceed.**

It means:

> *"You are waiting on a teammate. Before you start today's task, verify that their code has arrived, is merged, and works correctly. Do not assume. Do not skip the check. And know what to do if it is late."*

**Example:** Youssef starts executors on Monday Week 5 → He needs both Ayman's merged sockets and Mehdi's merged parser. The 📥 IN alert on Youssef's Monday row says: *"Pull main first. Compile. Verify. Only then start writing."*

---

## The Iron Contract — Zeroth Dependency (Day 1, Week 2)

> [!CAUTION]
> This is the **most important dependency in the entire project** and the only one with no sender or receiver — all three people produce it AND consume it simultaneously.

**`WebservContracts.hpp` must be finalized and agreed upon by ALL THREE on the first working day (Monday, Week 2).**

This file contains:
- `struct ServerConfig` — field names, types, nested `LocationBlock`
- `struct ClientData` — `recv_buffer`, `send_buffer`, `cgi_stdout_fd`, `cgi_pid`, `cgi_start`, `bytes_sent`
- `struct HttpRequest` — `method`, `uri`, `headers`, `body`, `is_complete`, `error_code`, `server_idx`
- `struct RouterDirective` — `type`, `resolved_path`, `error_code`, `redirect_url`
- `enum DirectiveType` — `SERVE_STATIC`, `UPLOAD`, `DELETE_FILE`, `RUN_CGI`, `REDIRECT`, `AUTOINDEX`, `ERROR`

**Rule:** Any change to a field name, type, or removal after Day 1 requires **unanimous agreement from all three** before touching a single file. One person unilaterally renaming `headers` to `http_headers` will break Youssef's CGI envp loop silently and cost the team a full debugging day in Week 5 or 6.

**If you need to change a struct field after Day 1:** Post in the group chat. Wait for both teammates to reply "OK". Only then change it. Update all usages in the same commit.

---

## Complete Dependency Table — All 13 Alerts

| # | Type | Deliverer | What is Delivered | Receiver | Must Deliver By | Receiver Needs By | Days of Slack | Cascade Risk |
|:---:|:---:|---|---|---|---|---|:---:|---|
| 0 | 🔐 JOINT | All three | `WebservContracts.hpp` locked | All three | **Mon Apr 7 (Day 1)** | Mon Apr 7 | 0 | 🔴 Every other dependency breaks if this changes |
| 1 | 📤 OUT | **Youssef** | Config parser merged to `main` | **Ayman** | Sat Apr 12 | Mon Apr 13 | 0 | 🔴 Direct blocker — Ayman cannot bind real ports |
| 2 | 📥 IN | ← Youssef | Receives config parser | **Ayman** | Sat Apr 12 | Sat Apr 12 sweep | 0 | 🔴 One-line fix unlocked — do not wait past Monday noon |
| 3 | 📤 OUT | **Ayman** | O_NONBLOCK sockets stable, `recv_buffer` filling | **Mehdi** | Tue Apr 15 | Wed Apr 16 | 1 | 🟡 Mehdi falls back to ifstream mock — 1 day delay max |
| 4 | 📥 IN | ← Ayman | Receives stable recv_buffer for wiring | **Mehdi** | Tue Apr 15 | Wed Apr 16 | 1 | 🟡 Check with Ayman Tuesday night — yes/no answer |
| 5 | 📤 OUT | **Ayman** | `generate_autoindex()` function delivered | **Youssef** | Sat Apr 19 | Thu Apr 23 | 4 | 🟡 4 days of slack — but if Sat slips → Thu skipped entirely |
| 6 | 📥 IN | ← Ayman | Receives `generate_autoindex()` signature | **Youssef** | Sat Apr 19 | Thu Apr 23 | 4 | 🟡 Pull and check before wiring — do not rewrite it yourself |
| 7 | 📤 OUT | **Mehdi** | Multipart field contract confirmed in writing | **Youssef** | Wed Apr 22 | Wed Apr 30 | 8 | 🟡 No written contract = Youssef guesses = 2h debug in Week 5 |
| 8 | 📤 OUT | **Ayman** | `feature/ayman-sockets` merged to `main` | **Whole Team** | Fri Apr 25 | Mon Apr 28 | 1 | 🔴 Week 6 assembly line cannot start without this |
| 9 | 📤 OUT | **Mehdi** | `feature/mehdi-parser` merged + 5 header keys confirmed | **Youssef** | Sat Apr 26 | Mon Apr 28 | 1 | 🔴 CGI envp silently wrong if header keys unconfirmed |
| 10 | 📥 IN | ← Ayman + Mehdi | Receives both merges on `main` | **Youssef** | Fri+Sat Apr 25-26 | Mon Apr 28 | 0 | 🔴 Pull first. Compile. Verify. Only then start executor |
| 11 | 📥 IN | ← Mehdi | Receives multipart contract for POST executor | **Youssef** | Wed Apr 22 | Wed Apr 30 | 0 | 🟡 Re-read the written agreement from Week 4 before coding |
| 12 | 📤 OUT | **Youssef** | `pipe_out[0]` + `cgi_pid` + `cgi_start` in `ClientData` | **Ayman** | Thu May 1 (EOD) | Thu May 1 (EOD) | 0 | 🔴 Ayman's CGI stub dormant without this — immediate activation |
| 13 | 📥 IN | ← Youssef | Receives CGI fork artifacts for poll integration | **Ayman** | Thu May 1 | Thu May 1 | 0 | 🔴 Watch the commit. Pull immediately. Activate the stub. |

---

## Risk Ranking — Who Breaks Others When They Slip

### 🔴 Ayman — Most Destructive if Late

Ayman is the **infrastructure layer**. Everyone else builds on top of his sockets.

| Slip | Who Loses | How Many Days Lost |
|---|---|---|
| Config parser not merged by Sat Apr 12 | Ayman (himself — waits for Youssef's parser) | 0 — only self |
| O_NONBLOCK sockets not ready by Tue Apr 15 | Mehdi (wiring day delayed) | 1 day |
| `generate_autoindex()` not pushed by Sat Apr 19 | Youssef (Week 4 Thursday skipped entirely) | 1 day |
| `feature/ayman-sockets` not merged by Fri Apr 25 | **Youssef + Mehdi + Week 6 start** | 1–3 days, cascades into Week 6 |

**Total downstream impact if everything slips:** Up to 5 lost person-days across the team.

> **Verdict:** Ayman is a **pure infrastructure blocker** at 3 separate hard deadlines. His slips do not hurt himself — they hurt everyone else. He must be the most disciplined about his own deadlines.

---

### 🟡 Youssef — Critical but More Self-Contained

Youssef **receives** the most dependencies (5 inputs) but his main delivery to others is 2 items:

| Slip | Who Loses | How Many Days Lost |
|---|---|---|
| Config parser not merged by Sat Apr 12 | Ayman | 1 day per day of slip |
| CGI fork artifacts not ready by Thu May 1 | Ayman (CGI stub stays dormant) | 1 day, CGI untested through Sat |

**Total downstream impact:** 1–2 people affected, 1–2 days lost.

> **Verdict:** Youssef is **most dependent on others** (receives from both Ayman and Mehdi). His self-delivery slips hurt Ayman, but Ayman has the config unblock as his only personal IN — and that is Week 2, leaving plenty of time. Youssef must focus most on verifying he received correctly from teammates before building on top.

---

### 🟢 Mehdi — Most Isolated, Late Risk Only in Week 4

Mehdi's parser work is independent-by-design (mock harness, no sockets needed).

| Slip | Who Loses | How Many Days Lost |
|---|---|---|
| Wiring day deferred (Week 3 Wed) | Mehdi only — 1 day of integration delayed | 1 day (self-impact only) |
| Multipart contract not confirmed Wed Apr 22 | Youssef — guesses wrong, debugs in Week 5 | 2h–4h (hidden cost) |
| Parser merge not done by Sat Apr 26 | Youssef cannot start executors with real data | 1 day per day of slip |

**Total downstream impact:** Low until Week 4 Saturday, then high.

> **Verdict:** Mehdi is **safe until Week 4 Saturday**, after which his parser merge becomes a hard blocker for Youssef's entire executor week. He must not let the comfort of the mock harness lull him into a late merge.

---

## Dependency Flow Diagram

```
Day 1 (Week 2 Mon)
┌──────────────────────────────────────────────────────────┐
│ ALL THREE: Lock WebservContracts.hpp — no changes after  │  ← 🔐 JOINT
└──────┬───────────────────┬────────────────────┬──────────┘
       │                   │                    │
       ▼                   ▼                    ▼
   Youssef             Mehdi                Ayman
(Config Parser)    (Parser - mock)      (Sockets - mock)

Week 2 Sat Apr 12:
  Youssef ──[Config merged]──────────────────▶ Ayman Week 3 Mon
                                               (binds real ports)

Week 3 Tue Apr 15:
  Ayman ──[O_NONBLOCK stable]───────────────▶ Mehdi Week 3 Wed
                                              (wires parser in)

Week 3 Sat Apr 19:
  Ayman ──[generate_autoindex()]────────────▶ Youssef Week 4 Thu
                                              (wires autoindex)

Week 4 Wed Apr 22:
  Mehdi ──[multipart contract written]──────▶ Youssef Week 5 Wed
                                              (POST upload executor)

Week 4 Fri Apr 25:
  Ayman ──[sockets merged to main]──────────▶ Youssef Week 5 Mon ──▶ Week 6 assembly
                                              (executors begin)

Week 4 Sat Apr 26:
  Mehdi ──[parser merged + header keys]─────▶ Youssef Week 5 Mon + Thu
                                              (executors + CGI envp)

Week 5 Thu May 1:
  Youssef ──[pipe_out[0] + cgi_pid]─────────▶ Ayman Week 5 Thu
                                              (CGI poll integration)
```

---

## What to Do When a Dependency Is Late

**If you are the RECEIVER and your 📥 IN has not arrived:**

1. **Do not wait silently.** Message your teammate immediately.
2. **Do not rewrite their code.** That wastes your time and creates merge conflicts.
3. **Fall back to the mock harness** — your `std::ifstream` test harness was built precisely for this.
4. **Set a deadline:** "If I don't have your code by [specific hour], I continue with mocks and we wire it tomorrow."
5. **Never absorb their delay silently.** Flag it. The team needs to know.

**If you are the SENDER and you are running late on a 📤 OUT:**

1. **Tell your teammate that night, not the next morning.** Every hour of silence they might spend waiting is an hour wasted.
2. **Give a real estimate:** "I will push by 9pm tonight" — not "soon" or "tomorrow".
3. **Push something partial** if full is not possible — even a stub with the agreed function signature unblocks them in many cases.
4. **There is no such thing as a silent late delivery.** If your teammate finds out by checking the repo themselves, trust is damaged.

---

## Summary — Dependency Count Per Person

| Person | 📤 OUTs Delivered | 📥 INs Received | Net Position |
|---|:---:|:---:|---|
| **Youssef** | 2 | 5 | Most dependent on others — verify before building |
| **Ayman** | 5 | 1 | Most critical to others — miss a deadline = team loses days |
| **Mehdi** | 3 | 2 | Most isolated — safe until Week 4 Sat, then hard deadline |
