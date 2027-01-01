# Only to read the archives of the sound banks: .7z and .xz (LZMA SDK 26.00, public domain), .bz2 (bzip2 1.0.8, BSD)
LZMA = $$PWD/external/7zip/C
BZIP2 = $$PWD/external/bzip2
DEFINES += Z7_ST Z7_EXTRACT_ONLY BZ_NO_STDIO
SOURCES += $$files($$LZMA/*.c) $$files($$BZIP2/*.c)
