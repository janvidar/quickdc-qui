# Translations

QuickDC is written in English, and each language beside it is a
`quickdc_<language>.ts` here, named for its locale: `quickdc_nb.ts`,
`quickdc_pt_BR.ts`. The build compiles every one it finds into the program,
together with Qt's own translation for the buttons and dialogs Qt draws itself,
and QuickDC speaks the system's language when there is one for it. Settings,
Appearance, offers the others.

To begin a language, from the repository root:

```sh
6.5.3/gcc_64/bin/lupdate src -no-obsolete -locations none -ts translations/quickdc_nb.ts
```

then translate it in Qt Linguist (`linguist translations/quickdc_nb.ts`) and
build. Once a file is here, the sources' new strings are brought into it with

```sh
cmake --build build --target update_translations
```

which leaves what is translated alone and marks what changed as unfinished.
Unfinished strings are shown in English.

## English's plurals

`quickdc_en.ts` is different: it holds only the strings counted with `%n`, and
gives each its English singular and plural, so that "%n hub(s)" reads "1 hub"
and "3 hubs". Qt would otherwise show the source as written. `update_translations`
keeps it to those strings (`-pluralonly`); a new one arrives unfinished, and
reads "1 hub(s)" until its two forms are filled in. Write a count with `%n` in
the source rather than choosing between two strings in the code - that choice
is English's, and another language may need three forms or one.
