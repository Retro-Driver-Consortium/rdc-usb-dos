# 0033: The shared lists' fragments

**Superseded by the maintainers' decision recorded in design record 0041: branches edit the shared files directly.**

**Status: superseded (record 0041); it was proposed and built.** Agreed under the maintainers' blanket decision once an independent review agrees it (`AGENTS.md`, "How work is done"). It decides no roadmap question: the maintainers' instruction to split the shared lists is its whole remit, and the choices below are the form that instruction takes. It is rdc-usb-windows's design record 0059 and rdc-usb-core's design record 0062, the same layout and the same script, in this repository.

**Roadmap:** none; a change of how work is done, for every lane. The maintainers asked for it in these words: "Split shared lists".

## 1. The problem

Nearly every branch adds to the same few files: the roadmap's questions and their notes, the README's status, the arrival manifest (`candidate/winusb/ARRIVAL.tsv`), the arrival plan and rename map (`scripts/arrival/candidate-winusb.json`, `renames-winusb.json`) and the range maps (`scripts/arrival/dos-ranges.json`, `tree-ranges.json`, `boot-ranges.json`). Two branches that each add a line at the end of one list conflict in git, so a batch of branches is merged by hand, and no branch merges on its own.

## 2. What changes, and what stays

- **Changes.** A lane writes what it adds to a shared list in a fragment of its own: `fragments/<lane>/<the shared file's path>`, `<lane>` its branch's name without `wt/`. A lane adds to and changes only its own fragments, and the batch gathers and deletes them, so two lanes never write the same file and a merge of their branches never conflicts on a list. `scripts/gather-fragments.py` folds the fragments into their shared files in a fixed order (section 4): the batch runs it as a step, commits the result and the fragments' deletion. Every check that reads a shared list reads it with its fragments gathered (section 5), so a lane's branch passes its checks without touching the shared file.
- **Stays.** The shared files keep their form, their place and their readers; after a gather each is the file it would have been had the lanes edited it in turn. An edit of a line already in a shared list (a task line ticked, a question's text changed, a status line reworded) is still an edit of the shared file: fragments add, they do not rewrite, except a manifest's row, which a fragment may replace whole (section 3). `scripts/gather-fragments.py` is the same file as rdc-usb-windows's and rdc-usb-core's, so that one rule serves all three; it differs here only in the sentence of its head comment that names the check that reads the roadmap, `check-lists.py` in place of their `check-lists.ps1`.

## 3. The forms

The form is set by the shared file's extension; each is append-only and keyed so that a fragment never needs another lane's file to read.

- **`.md`, the roadmap and the READMEs.** Blocks, each opened by a directive line: `<!-- question N -->` (a new Open question, placed by number in "## Open questions"), `<!-- note to question N -->` (lines at the end of question N's entry), `<!-- note to task N.M -->` (lines after task N.M's line and its indented lines), `<!-- end of section TITLE -->` (lines at the end of a section, a blank line first where they are a paragraph of their own) and `<!-- end of list in section TITLE -->` (a new item after the last of that section's first list, as a README's status line). A question number already in the roadmap or in another fragment is refused; so is a note to a question or task the file does not have once.
- **`.tsv`, the arrival manifest.** A manifest with the shared header. A row for a file the shared manifest lists replaces that row (how a lane's changed file gets its new SHA-256); any other row is added after the shared rows. A file two fragments list is refused, and so is a row the shared manifest holds unchanged.
- **`.json`, the arrival plan, the rename map and the range maps.** An object whose keys are lists of the shared object; their items are added after the shared items. An item already in the list is refused. The shared file must be in the form the arrival tools write (indent 2, CRLF); every such file in the tree is.

Every fragment is ASCII with CRLF line endings, as every tracked file, and `check-text.py` holds it to that like any other.

## 4. The order

Lanes in the ordinal order of their folders' names; in a lane, blocks or rows as written; questions by number wherever they come from. The same fragments always give the same bytes, whatever order the branches were merged in.

## 5. The checks

- `scripts/check-lists.py` runs `gather-fragments.py check` when `fragments/` holds any entry but `README.md` (a lane's folder, or a stray file, which gather-fragments.py refuses as not a lane's folder): every fragment of every list is gathered in memory, and a refused one fails the check, and so the build. It then reads the roadmap with its fragments gathered; `--fix` writes the shared file alone.
- `scripts/arrival/arrival.py` reads its plan and its manifest through `gather-fragments.py`'s `read_json` and `read_manifest`, so a lane's plan file and manifest row are counted, and it passes the core's arrival tools it calls gathered copies of the plan and the rename map, in scratch files removed after the call, so a lane's plan file and rename-map row are counted there too. The core's arrival tools read the plan and the map they are given themselves; they do not gather fragments.
- `scripts/arrival/dosranges.py` reads its map, its `source_repo` and its snapshot files through `gather-fragments.py`'s `read_json`, and gives rdc-usb-core's `read_plan` a gathered copy of a map that has fragments, in a scratch file removed after the read.
- A tool that writes a list in place (`arrival.py make`, `dosranges.py make`) still writes the shared file; `gather-fragments.py split --lane <lane> <file>` then moves what it added into the lane's fragment and puts the shared file back.

## 6. How it is tested

`tests/test-gather-fragments.py`, copied from rdc-usb-core's: the order (questions by number across lanes, notes and rows by lane, the same bytes twice); the refusals (a question number twice, in two fragments or against the roadmap; a bad fragment of each form; a row two lanes give; a layout fault); the commands (`gather` writes and deletes, `check` after it finds nothing, nothing written when one is refused, `split`); and this tree's own lists, each split into two lanes' fragments and gathered again to the file's bytes. It differs from the reference in the list of this tree's shared JSON lists it tests, which names `candidate-winusb.json`, `renames-winusb.json`, `dos-ranges.json`, `tree-ranges.json` and `boot-ranges.json` in place of rdc-usb-core's permitted differences and range maps, and in the cases added for this tree's checks: a stray file under `fragments/` refuses `check-lists.py`'s run, and `arrival.py`'s `gathered_path` gives a gathered copy of a plan a fragment adds to. `check-lists.py`'s own run holds the roadmap's gathered form to its tests.
