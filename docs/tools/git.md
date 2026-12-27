# Git in the editor

spark has git built in: the state of the files, commit, history, differences, branches, pull and push. It runs the **`git` program of the system** (found as `Setup.Tools.Find("git")`,
the PATH) as a job and reads its answers (`git status --porcelain=v2 --branch`, `diff`, `log`, `branch`, `stash`, ...), so git has to be installed. Everything git can do (ssh addresses,
credential helpers, signing, hooks) works as it does on the command line, and nothing is stored by spark.

## spark in fire

* **Credentials:** git runs with `GIT_TERMINAL_PROMPT=0` and `GCM_INTERACTIVE=never`: there is **no password dialog**. A server works when git finds the credentials itself - a credential helper
  (`git config --global credential.helper ...`, the Git Credential Manager on Windows and macOS) or an SSH agent. When it does not, the notice at the top of the panel says so, with git's own words.
* **Identity:** the name and address of a commit come from the configuration of git (`user.name`, `user.email`). When a commit (or a merge, a cherry-pick, an annotated tag) fails because git does not
  know who you are, the **Commit Identity** dialog opens by itself: a name, an e-mail address and where they are valid - *this repository* (`git config user.name` in its `.git/config`) or *all
  repositories* (`git config --global`). The commit that failed is made again when you save (**Cancel** leaves the message in the box and the notice says what is missing). *Git > Commit Identity...*
  opens the same dialog at any time and shows what is set. Only `git config` is run; nothing is stored by spark.
* **Language:** git runs with `LC_ALL=C`, so the messages of git are the ones spark recognises; the sentences you read are the translated ones of spark.
* **File letters in the Explorer:** a file that differs from the last commit has a coloured letter behind its name - `M` changed (orange), `A` added and `U` new (green), `D` deleted and `!` conflict
  (red), `R` renamed (violet) - and a folder, a project and the solution that hold such files have a `*`. One `git status --porcelain=v2` serves all rows (no process per file): it is read when
  the repository is found, after every command, after a save (once per burst, after a short rest) and now and then, and the letters only follow when the status changed. *Git > File States in the
  Explorer* switches it off (setting `spark.explorerGitMarks`); the entry is off where the folder is no repository or git is not found.
* **Status bar:** `git: main  2 to push, 1 to pull  3 changed` - the branch (a detached head says so), the distance to the server, an unfinished merge / rebase / cherry-pick / revert, and how many
  files changed. A click opens the Repository view. It is not shown without a repository.

## The Git panel

A tab beside the Solution Explorer (*View > Git*, or *Git > Show Git Panel*):

* **The branch** and how far it is from the server's branch: commits to push, commits to pull (as of the last fetch), up to date, or not on the server yet.
* **The strip**: Fetch, Pull, Push, Refresh; Stage, Unstage, Discard; Branches, Stash, History.
* **The message** and **Commit** or **Commit & Push**; **Ctrl+Enter** in the message box commits, too (`UI.TextArea.OnKey`, a hook for any key: [controls](../ui/controls.md)). Commit takes what
  is staged; when nothing is staged it asks whether all changes go in. Unsaved documents are saved first.
* **The lists** *Staged Changes*, *Changes*, *Untracked* and *Stashes*: each file with its letter (`M` changed, `A` added, `D` deleted, `R` renamed, `U` new, `!` conflict). *Stage* / *Unstage*
  take the selected rows (a heading takes its list). A file that is staged and then changed again is in both lists. Single lines cannot be staged.
* **Buttons on the rows:** while the pointer is on a file (or the heading of a list) its buttons come up at the right edge - **+** stages, **back arrow** unstages, **curved arrow** discards (asks
  first, as in the context menu); the tooltip of a button names it. Everything the strip and the context menu do.
* **A new folder** (everything in it untracked) is one row `name/`, as `git status` shows it; its menu lists its files below the row and takes them away again.
* **The context menu** of a row: open, show the changes, stage / unstage, discard (a new file: delete), and for a new file or folder a line in the `.gitignore`; of a stash: apply, pop, drop.
* While a merge is not finished (conflicts after a pull): solve the conflicts, stage the files, commit. A rebase that stopped is continued in the Repository view (*Commit* in the panel refuses then
  and says so).

The panel is read again after every git command, after a save (once per burst) and now and then - in the background, never on the thread of the user interface, with new folders collapsed.

## The Repository view

It opens with *Git > Repository* or a click on the status bar: a window of its own, modal for spark (Escape or *Close*). Left: the **head**, the **branches** (`*` the current one, how far each is from its
server), the **servers'** branches, the **tags** and the **stashes**; a click on one chooses its commit, a double click on a branch switches to it. Middle: the **commits of all branches** (also
those of the servers and the tags), newest first, as a **graph**: a lane for every line that is open, a ring for a merge, the commit you are on circled; names as chips at their commits (blue the
branches, `*` the current one, orange the servers', yellow the tags); id, date and author at the right. They are read in pages of 300 (the last row reads the next page). Above, in a **tool strip of symbols**: **Fetch**, **Pull**,
**Push**, **Stash...**, **Refresh** (the text stands beside the symbol only at *Fetch* - its arrow would be taken for Pull - and at *Stash...*, which is used rarely; every one
has a tooltip with its name and what it does), and three filters - the text of the message, the author, a path - applied with Enter (or after you stopped typing; the lines of the graph are left out while a
filter is on). Right: the header of the commit (`git show --format=fuller`), the **files** it changed (`A` / `M` / `D` / `R`; against the first parent for a merge, a root commit against nothing)
and the **changes** of the file you pick.

* The **context menu of a commit** (right click): *Check out* (a detached head), *New branch here...*, *New tag here...*, *Cherry-pick onto main...*, *Revert...*, *Merge into main...*, *Rebase main
  onto this...*, *Reset main to this* (*Soft*, *Mixed*, *Hard*), *Copy the id*. A **branch** adds *Switch to* and *Delete branch*; a **server's branch** *Check out as a local branch*; a **tag**
  *Push tag* (to `origin`) and *Delete tag*; a **stash** *Apply*, *Pop*, *Drop*. Every row has a tooltip.
* Every command **asks first, in a strip under the toolbar** (there is only one dialog at a time), with a field for a name or a message where it needs one. The question **names what is lost**:
  *Reset* tells the commits that leave the branch (the first five) and how many of them are in no other branch, tag or server's branch (lost, only the reflog knows them), and for *Hard* the number
  of files with uncommitted changes that are thrown away; *Rebase* says that the commits get new ids (a forced push follows if the branch is on a server); a branch that is not fully merged
  is deleted only after a second question; *Abort* says that everything the operation did is undone.
* A **merge, rebase, cherry-pick or revert that stops** (conflicts, or a step that needs you) leaves git in the middle of it: a **banner** over the graph says what stopped - for a rebase *step 2 of 5*
  - with **Continue** (open documents are saved first; the files must be staged), **Skip** (not for a merge) and **Abort** (asks). The Git panel shows the files with `!`, the status bar says
  *merge not finished*, and *Commit* in the panel refuses during a rebase and says to use the view.
* Long commands run as jobs (the window stays alive); `Reload` reads the branches, tags, stashes and the first page again after every command.
* Not in the view: an interactive rebase (reorder, squash), a forced push, ssh remotes are as git has them; a switch with uncommitted changes shows git's refusal (no stash and carry over).

## The Git menu

| command | what it does |
|---|---|
| Create Repository... | makes a repository in the folder of the open solution or project, with a `.gitignore` for what a build writes (`out/`, `obj/`, `pub/`, `*.fpk`), and offers the first commit in the Git panel |
| Clone Repository... | copies a repository from its address into a folder of its own and opens its solution or project |
| Commit... | shows the Git panel with the cursor in the message |
| Pull | fetches and joins the server's changes (fast-forward, or a commit that joins them). Files with conflicts get the usual `<<<<<<<` `=======` `>>>>>>>` markers and a `!`: edit them, stage them, commit |
| Push | sends the commits of the current branch (the first time the branch follows the server's); a server that has changes you do not have says so: pull first |
| Fetch | gets the server's commits without joining them |
| Server Address... | the address of the repository on the server (`origin`: https or ssh); the repository has to exist there (an empty one is fine) |
| Repository (Branches, Graph, Rebase, Reset) | the Repository view |
| History... / History of This File... | the commits (newest first) and what the selected one changed; for a file also across renames |
| Show Changes / Discard Changes of This File | the differences of the active file against the last commit; back to the last commit (asks first) |
| Branches... | the branches of the repository and of the servers: switch (a server's branch gets a local one that follows it), make a new one at the current commit, delete one |
| Commit Identity... | name and e-mail address of the commits |
| File States in the Explorer | the letters in the Solution Explorer on or off |
| Show Git Panel, Refresh | the panel; read the state again (git was used outside of spark) |

## Files that change on disk

A pull, a switch of the branch, a discard - in spark or with git outside of it - and any other program can change the files spark holds. spark watches the folders of the open documents (`DiskWatch`)
and remembers what it read or wrote last (the content, not only the time):

| what changed | what happens |
|---|---|
| an open document without unsaved changes | it is read again; the status bar says so |
| an open document with unsaved changes | spark asks whether to reload it and lose your changes; **Show Diff** shows what is on the disk and what the editor holds, the question stays open |
| the file of an open document was deleted | spark asks: **Keep** it as an unsaved document (saving writes the file again) or **Close** it |

## Not (yet) there

Marks of changed lines in the editor margin, staging single lines, an interactive rebase (reorder, squash, edit), a forced push. A switch with uncommitted changes that are in the way shows git's
refusal (commit, stash or discard first). Everything git can do beyond that works as usual outside of spark.

## The code and its tests

`tools/spark/services/72_git.fire` (`IGit`, `GitCli`, the parsers, `GitGraphLayout`, `GitMarks`) and `71_gitclone.fire`; `tools/spark/app/Git.fire` (the panel, its row buttons and dialogs, the
identity dialog), `GitRepository.fire` (the Repository view), `Clone.fire`, `Explorer.fire` (the letters), `Disk.fire` (files that change on disk). Tests: `git_tests.fire`, `git_clone_tests.fire`
(services: a real repository in a temp folder, a folder as the server: the lanes, tags, cherry-pick, revert, reset, merge and rebase with a conflict, continue / skip / abort, the identity, the
marks) and, in the app, `git_panel_tests.fire`, `git_extras_tests.fire`, `git_repo_tests.fire` (with the picture `git-repository`); all are left out where there is no `git`
([testing](testing.md)).
