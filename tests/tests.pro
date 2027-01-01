# One test program per topic, run them all with "make check"
TEMPLATE = subdirs
SUBDIRS = app engine playback learn songinfo devices settings mainwindow translations strings guitarpro reviewview review recorder recording sessions
engine.depends = app
playback.depends = app
learn.depends = app
songinfo.depends = app
devices.depends = app
settings.depends = app
mainwindow.depends = app
translations.depends = app
strings.depends = app
guitarpro.depends = app
reviewview.depends = app
review.depends = app
recorder.depends = app
recording.depends = app
sessions.depends = app
