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
