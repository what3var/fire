# Roadmap

What is planned for the language and its libraries. The points come from writing this reference: every gap that showed up while the examples were
tested is listed here. The order inside a group is the suggested order of work.

[Back to the contents](README.md)

The larger plan (targets, linkage, sizes, scenes) is in [Roadmap: fire in fire](../ROADMAP.md); tasks and `await` have [their own](../ROADMAP_TASKS.md).

## 1. Standard library

Nothing open. (Numbers from text with `int.Parse` and `int.TryParse`: [Strings](06-strings.md#numbers-from-text).)

## 2. Language

Nothing open. (Captures: [ROADMAP_TASKS](../ROADMAP_TASKS.md); lambda types with `ref` parameters: [Lambdas](12-lambdas.md#ref-parameters).)

## 3. Type checker

Nothing open here; the questionable points are in [ROADMAP 25](../ROADMAP.md#25-geschlossene-arrays-offenes).

## 4. Runtime and native backend

| # | Task | Why |
|---|---|---|
| 4.1 | Conformance tests that compare the error texts of VM and native for every run-time error | the texts match for all errors found so far, but they are checked by single tests |

## 5. Documentation and tools

| # | Task | Why |
|---|---|---|
| 5.1 | Run every code block of these pages in the test suite (VM and native), so the reference cannot go out of date | the programs among the examples are checked by hand (`forge diagnostics` over every block), nothing in the test suite does it |
| 5.4 | Solutions for the exercises (a `solutions` folder with one `.fire` file per exercise) | self-study |
| 5.5 | A German translation of the reference | the editor has an English UI, but users may prefer German texts |
