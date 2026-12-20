# Prompt for a tight README

Fill in the brackets, then paste everything below the line into Claude Code in the project's folder.

---

Rewrite this project's README. These are the facts only I know:

- Problem it fixes: [what goes wrong, in a sentence or two]
- Fits: [hardware, versions, setup]. Doesn't fit: [what to keep away from]
- Tested, with the result: [each thing you ran, and the date if you have it]
- Not tested: [list]
- What it costs the user: [what they give up, or "nothing"]
- Git when done: [leave uncommitted / commit / commit and push to main]

If a bracket is still blank, or the repo says something different, ask me once, in one message, before you write.

Match the length and tone of this one:
https://raw.githubusercontent.com/ttroutman/meshcore-rak1w-repeater/372d2aac1a492e77525d786a96cfc1299b67613a/README.md

Keep it under 450 words including commands, in this order:

1. **Problem**, **Fix** and **For**, a few short sentences each, with no introduction.
2. **Does it work?** One table of part and result. Everything untested goes in one row marked "Untested".
3. **Build or install.** Commands I can paste, with a short comment on each. A warning goes beside the command it's about.
4. **Check it** and **go back**. How to tell it worked, and how to undo it.
5. One line of links into docs/, then credits with a link for every source.

Rules:

- Write like the person who built it, talking to someone with the same problem. Short, plain sentences.
- State facts. No hedging, sales talk, rhetorical questions or guesses about failures nobody has seen.
- Don't claim a test that isn't on my list.
- Say each thing once. If a table says it, the text doesn't.
- Move detail into docs/, existing files first. Don't drop a credit, a link or a safety warning.
- Edit Markdown only. Keep the effort low: read this repo, open a linked source only to check a claim, no subagents.

Before you finish, check the word count, the commands, every link and anchor, and that nothing private is in there
(keys, passwords, locations).

Then give me the word count before and after, and one line for each fact you removed. Nothing else.
