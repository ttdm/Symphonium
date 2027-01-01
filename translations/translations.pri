# The translations are compiled by lrelease and embedded in the executable, in :/i18n
LANGUAGES = de es fr id it ja ko pl pt_BR ru tr vi zh_CN

CONFIG += lrelease embed_translations
for (language, LANGUAGES) {
    TRANSLATIONS += $$PWD/symphonium_$${language}.ts

    # The texts of Qt itself: translated by Qt, or by us when it does not know the language
    QT_TEXTS = $$[QT_INSTALL_TRANSLATIONS]/qtbase_$${language}.qm
    exists($$PWD/qtbase_$${language}.ts): EXTRA_TRANSLATIONS += $$PWD/qtbase_$${language}.ts
    else: exists($$QT_TEXTS): qt_texts.files += $$QT_TEXTS
    else: warning("No Qt translation for $$language")
}
qt_texts.base = $$[QT_INSTALL_TRANSLATIONS]
qt_texts.prefix = /i18n
RESOURCES += qt_texts

# qmake forgets that the resources need the .qm files when they do not exist yet: a parallel build could fail
ALL_TRANSLATIONS = $$TRANSLATIONS $$EXTRA_TRANSLATIONS
for (translation, ALL_TRANSLATIONS) {
    translation = $$basename(translation)
    rcc.depends += .qm/$$replace(translation, \\.ts$, .qm)
}
