# Gittree

![Gittree: a repository's commits as a tree, with the selected commit's ID and changes beside it](docs/screenshot.png)

See the commits of any Git repository as a tree, branch by branch. Click a
commit and its full commit ID is there to copy, with who wrote it, when, why,
and which files changed.

- **Every branch at once**, or only the one you pick, local or on a remote.
- **The graph** gives each line of work a lane and a color. A hollow dot is a
  merge, and the ringed one is what is checked out.
- **Any repository**: pick one from the list, which has the ones opened before and
  the ones found under your home folder, type a path, or browse to it. Bare
  repositories and worktrees work too.
- **Live**: commits, branches and checkouts made elsewhere show up by themselves.

It only reads: nothing in the repository is changed and nothing is fetched. It
follows the Omarchy theme and language, live (English and Danish so far).

## Start

From the app launcher, or in a terminal:

```sh
gittree              # the repository you are in, else the last one opened
gittree ~/Work/shop  # this one
```

The first 5,000 commits are read, and **Show older commits** at the end reads
5,000 more.

## Keys

| Key | Does |
| --- | --- |
| `↑` `↓` | Previous or next commit |
| `PgUp` `PgDn` | A page up or down |
| `Home` `End` | First or last commit |
| `C` | Copy the commit ID |
| `Esc` | Close the commit |
| `Shift+↑` `Shift+↓` | Previous or next branch |
| `A` | Show all branches |
| `O` | Open another repository |
| `?` | Show the shortcuts |
| `Q` | Quit |

## Build

Needs `git`, `cmake`, a C++ compiler and Qt 6 (base, declarative, svg, wayland),
all part of Omarchy.

```sh
bin/build
bin/test
cmake --install build --prefix ~/.local   # puts it in the app launcher
```

MIT licensed.
