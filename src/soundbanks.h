// The sound banks of the built-in synthesizer: which ones exist, and where they are on this computer.

#ifndef SOUNDBANKS_H
#define SOUNDBANKS_H

#include <QString>

namespace SoundBanks
{
QString folder();   // where the downloaded ones are
QString mainBank(); // path of the one that has every instrument, empty if it is missing
}

#endif // SOUNDBANKS_H
