#include "librarypanel.h"
#include "gamemanager.h"
#include "theme.h"
#include "widgets.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

enum { PathRole = Qt::UserRole, ComposerRole, DurationRole, FolderRole };

// A song: its title, its composer below, its duration on the right. A group: an arrow, its name, its number of songs.
class SongDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const int line = option.fontMetrics.height();
        if (!index.parent().isValid()) return QSize(100, line + 16);
        return QSize(100, index.data(ComposerRole).toString().isEmpty() ? line + 12 : 2 * line + 10);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const bool isGroup = !index.parent().isValid();
        const bool selected = option.state & QStyle::State_Selected;
        const QRect box = option.rect.adjusted(6, 1, -6, -1);
        if (selected || (!isGroup && option.state & QStyle::State_MouseOver))
        {
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? Theme::ivory : QColor(0x2A, 0x2A, 0x2F));
            p->drawRoundedRect(box, 7, 7);
        }
        const QColor soft = selected ? QColor(0x55, 0x52, 0x4B) : Theme::softText;
        QFont bold = option.font;
        bold.setWeight(QFont::DemiBold);
        QRect text = box.adjusted(10, 0, -10, 0);

        const QString right = isGroup ? QString::number(index.model()->rowCount(index)) : timeText(index.data(DurationRole).toDouble());
        p->setFont(option.font);
        p->setPen(soft);
        p->drawText(text, Qt::AlignRight | Qt::AlignVCenter, right);
        text.setRight(text.right() - option.fontMetrics.horizontalAdvance(right) - 8);

        const QString title = index.data(Qt::DisplayRole).toString();
        p->setFont(bold);
        const QFontMetrics metrics(bold);
        if (isGroup)
        {
            const QPointF c(text.left() + 3, text.center().y() + 1);
            QPolygonF arrow = option.state & QStyle::State_Open ? QPolygonF({c + QPointF(-4, -2), c + QPointF(4, -2), c + QPointF(0, 3)})
                                                                : QPolygonF({c + QPointF(-2, -4), c + QPointF(-2, 4), c + QPointF(3, 0)});
            p->setBrush(soft);
            p->setPen(Qt::NoPen);
            p->drawPolygon(arrow);
            p->setPen(soft);
            text.setLeft(text.left() + 14);
            p->drawText(text, Qt::AlignVCenter, metrics.elidedText(title, Qt::ElideRight, text.width()));
        }
        else
        {
            const QString composer = index.data(ComposerRole).toString();
            QRect line = text;
            if (!composer.isEmpty()) line.setHeight(text.height() / 2 + 1);
            p->setPen(selected ? Theme::window : option.palette.color(QPalette::Text));
            p->drawText(line, composer.isEmpty() ? Qt::AlignVCenter : Qt::AlignBottom, metrics.elidedText(title, Qt::ElideRight, text.width()));
            line.setTop(line.bottom());
            line.setBottom(text.bottom());
            p->setFont(option.font);
            p->setPen(soft);
            p->drawText(line, Qt::AlignTop, option.fontMetrics.elidedText(composer, Qt::ElideRight, text.width()));
        }
        p->restore();
    }
};

LibraryPanel::LibraryPanel(GameOptions &options, QWidget *parent) : QWidget(parent), options(options)
{
    setObjectName("libraryPanel");
    setAttribute(Qt::WA_StyledBackground);

    search = new QLineEdit;
    search->setPlaceholderText(tr("Search"));
    search->setClearButtonEnabled(true);
    search->setFocusPolicy(Qt::ClickFocus);
    connect(search, &QLineEdit::textChanged, this, &LibraryPanel::filter);
    connect(search, &QLineEdit::returnPressed, search, &QWidget::clearFocus);

    tree = new QTreeWidget;
    tree->setObjectName("library");
    tree->setHeaderHidden(true);
    tree->setRootIsDecorated(false);
    tree->setIndentation(0);
    tree->setItemDelegate(new SongDelegate(tree));
    tree->setMouseTracking(true);
    tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tree->setExpandsOnDoubleClick(false); //one click is enough
    tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree, &QWidget::customContextMenuRequested, this, &LibraryPanel::showMenu);
    connect(tree, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem *item) { if (!item->parent()) item->setExpanded(!item->isExpanded()); });
    connect(tree, &QTreeWidget::itemSelectionChanged, this, [this]() {
        const QList<QTreeWidgetItem *> items = tree->selectedItems();
        if (items.isEmpty() || items[0]->data(0, PathRole).toString() == selectedSong) return;
        selectedSong = items[0]->data(0, PathRole).toString();
        emit songSelected(selectedSong);
    });
    QShortcut *remove = new QShortcut(QKeySequence::Delete, tree);
    remove->setContext(Qt::WidgetShortcut);
    connect(remove, &QShortcut::activated, this, [this]() { if (!tree->selectedItems().isEmpty()) removeItem(tree->selectedItems()[0]); });

    QPushButton *files = new QPushButton(tr("+ Files")), *folder = new QPushButton(tr("+ Folder"));
    for (QPushButton *button : {files, folder}) button->setFocusPolicy(Qt::NoFocus);
    connect(files, &QPushButton::clicked, this, &LibraryPanel::chooseFiles);
    connect(folder, &QPushButton::clicked, this, &LibraryPanel::chooseFolder);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->setContentsMargins(10, 0, 10, 0);
    buttons->addWidget(files);
    buttons->addWidget(folder);
    QHBoxLayout *top = new QHBoxLayout;
    top->setContentsMargins(10, 0, 10, 0);
    top->addWidget(search);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 10, 0, 10);
    layout->addLayout(top);
    layout->addWidget(tree, 1);
    layout->addLayout(buttons);
    setMinimumWidth(200);
}

QString LibraryPanel::songTitle(const QString &path)
{
    const QString name = QFileInfo(path).completeBaseName();
    const int separator = name.indexOf(" - ");
    return separator > 0 ? name.mid(separator + 3).trimmed() : name;
}

QString LibraryPanel::songComposer(const QString &path)
{
    const QString name = QFileInfo(path).completeBaseName();
    const int separator = name.indexOf(" - ");
    return separator > 0 ? name.left(separator).trimmed() : QString();
}

double LibraryPanel::durationOf(const QString &path)
{
    auto known = durations.constFind(path);
    if (known != durations.constEnd()) return *known;
    smf::MidiFile file;
    double duration = -1;
    if (GameManager::readMIDIFile(file, path))
    {
        file.doTimeAnalysis();
        duration = GameManager::durationInSeconds(file);
        durations[path] = duration; //an invalid file may be replaced later
    }
    return duration;
}

bool LibraryPanel::isEmpty() const { return tree->topLevelItemCount() == 0; }

QTreeWidgetItem *LibraryPanel::addGroup(const QString &name, const QString &folder)
{
    QTreeWidgetItem *group = new QTreeWidgetItem({name});
    group->setData(0, FolderRole, folder);
    group->setFlags(Qt::ItemIsEnabled);
    group->setToolTip(0, QDir::toNativeSeparators(folder));
    tree->addTopLevelItem(group);
    return group;
}

void LibraryPanel::addSong(QTreeWidgetItem *group, const QString &path)
{
    QTreeWidgetItem *song = new QTreeWidgetItem({songTitle(path)});
    song->setData(0, PathRole, path);
    song->setData(0, ComposerRole, songComposer(path));
    song->setData(0, DurationRole, durationOf(path));
    song->setToolTip(0, QFileInfo(path).completeBaseName());
    group->addChild(song);
    if (path == selectedSong) tree->setCurrentItem(song);
}

static bool byName(const QString &a, const QString &b) { return QString::localeAwareCompare(a, b) < 0; }

void LibraryPanel::reload(bool reportProblems)
{
    QSet<QString> collapsed;
    for (int i = 0; i < tree->topLevelItemCount(); i++)
        if (!tree->topLevelItem(i)->isExpanded()) collapsed << tree->topLevelItem(i)->data(0, FolderRole).toString();

    {
        const QSignalBlocker blocker(tree); //the same song stays selected
        tree->clear();
        QSet<QString> added; //a file can be in the library alone and through its folder

        QList<QDir> folders(options.dirLibrary.begin(), options.dirLibrary.end());
        std::sort(folders.begin(), folders.end(), [](const QDir &a, const QDir &b) { return byName(a.dirName(), b.dirName()); });
        for (const QDir &folder : folders)
        {
            QStringList songs;
            for (const QFileInfo &file : folder.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase))
            {
                const QString path = file.filePath();
                if (options.hiddenFiles.contains(path) || added.contains(path) || durationOf(path) < 0) continue;
                added << path;
                songs << path;
            }
            if (songs.isEmpty())
            {
                if (reportProblems) emit message(folder.exists() ? tr("No song in the folder \"%1\".").arg(folder.dirName())
                                                                 : tr("Folder not found: %1").arg(QDir::toNativeSeparators(folder.path())));
            }
            QTreeWidgetItem *group = addGroup(folder.dirName(), folder.path()); //even empty, to be able to remove it
            std::sort(songs.begin(), songs.end(), byName);
            for (const QString &path : songs) addSong(group, path);
        }

        QStringList songs, missing;
        for (const QString &path : options.fileLibrary)
        {
            if (added.contains(path)) continue;
            added << path;
            if (durationOf(path) >= 0) songs << path;
            else missing << QFileInfo(path).fileName();
        }
        if (reportProblems && !missing.isEmpty()) emit message(tr("Unable to read: %1").arg(missing.join(", ")));
        if (!songs.isEmpty())
        {
            QTreeWidgetItem *group = addGroup(tr("My files"), QString());
            std::sort(songs.begin(), songs.end(), byName);
            for (const QString &path : songs) addSong(group, path);
        }
        for (int i = 0; i < tree->topLevelItemCount(); i++)
            tree->topLevelItem(i)->setExpanded(!collapsed.contains(tree->topLevelItem(i)->data(0, FolderRole).toString()));
    }
    filter(search->text());
    if (tree->selectedItems().isEmpty() && !selectedSong.isEmpty())
    {
        selectedSong.clear();
        emit songSelected(QString());
    }
    emit contentChanged();
}

void LibraryPanel::filter(const QString &text)
{
    const QStringList words = text.split(' ', Qt::SkipEmptyParts);
    for (int i = 0; i < tree->topLevelItemCount(); i++)
    {
        QTreeWidgetItem *group = tree->topLevelItem(i);
        bool anySong = false;
        for (int j = 0; j < group->childCount(); j++)
        {
            QTreeWidgetItem *song = group->child(j);
            const QString all = song->text(0) + ' ' + song->data(0, ComposerRole).toString() + ' ' + group->text(0);
            const bool matches = std::all_of(words.begin(), words.end(), [&](const QString &word) { return all.contains(word, Qt::CaseInsensitive); });
            song->setHidden(!matches);
            anySong = anySong || matches;
        }
        group->setHidden(!words.isEmpty() && !anySong);
        if (!words.isEmpty() && anySong) group->setExpanded(true);
    }
}

void LibraryPanel::chooseFiles()
{
    addFiles(QFileDialog::getOpenFileNames(this, tr("Add songs"), QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
                                           tr("Songs (%1)").arg("*.mid *.midi *.gp3 *.gp4 *.gp5 *.gpx *.gp *.MID *.MIDI *.GP3 *.GP4 *.GP5 *.GPX *.GP") + ";;" + tr("All files") + " (*)"));
}

void LibraryPanel::chooseFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Add a folder of songs"), QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    if (!folder.isEmpty()) addFolder(folder);
}

void LibraryPanel::addFiles(const QStringList &files)
{
    QStringList invalid;
    bool changed = false;
    for (const QString &path : files)
    {
        if (durationOf(path) < 0) { invalid << QFileInfo(path).fileName(); continue; }
        changed = options.hiddenFiles.removeAll(path) > 0 || changed;
        const bool isInAFolder = std::any_of(options.dirLibrary.begin(), options.dirLibrary.end(),
                                             [&](const QDir &folder) { return folder == QFileInfo(path).dir(); });
        if (isInAFolder || options.fileLibrary.contains(path)) continue;
        options.fileLibrary << path;
        changed = true;
    }
    if (!invalid.isEmpty()) emit message(tr("Not a valid file: %1").arg(invalid.join(", ")));
    if (!changed) return;
    options.isConfigModified = true;
    reload();
}

void LibraryPanel::addFolder(const QString &path)
{
    const QDir folder(path);
    const QFileInfoList files = folder.entryInfoList(QDir::Files);
    if (std::none_of(files.begin(), files.end(), [this](const QFileInfo &file) { return durationOf(file.filePath()) >= 0; }))
    {
        emit message(tr("No song in the folder \"%1\".").arg(folder.dirName()));
        return;
    }
    for (const QFileInfo &file : files) options.hiddenFiles.removeAll(file.filePath());
    if (!options.dirLibrary.contains(folder)) options.dirLibrary << folder;
    options.isConfigModified = true;
    reload();
}

void LibraryPanel::showMenu(const QPoint &position)
{
    QTreeWidgetItem *item = tree->itemAt(position);
    if (!item) return;
    QMenu *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QString path = item->data(0, PathRole).toString(), folder = item->data(0, FolderRole).toString();
    const bool isGroup = !item->parent();
    menu->addAction(isGroup && folder.isEmpty() ? tr("Remove all these files from the library") : tr("Remove from the library"), this, [=, this]() {
        for (int i = 0; i < tree->topLevelItemCount(); i++) //the list may have changed since
        {
            QTreeWidgetItem *group = tree->topLevelItem(i);
            if (isGroup && group->data(0, FolderRole).toString() == folder) { removeItem(group); return; }
            for (int j = 0; j < group->childCount() && !isGroup; j++)
                if (group->child(j)->data(0, PathRole).toString() == path) { removeItem(group->child(j)); return; }
        }
    });
    menu->popup(tree->viewport()->mapToGlobal(position));
}

//the files stay on the disk
void LibraryPanel::removeItem(QTreeWidgetItem *item)
{
    const auto folders = options.dirLibrary;
    const auto files = options.fileLibrary;
    const auto hidden = options.hiddenFiles;
    const QString name = item->text(0);

    if (!item->parent())
    {
        const QString folder = item->data(0, FolderRole).toString();
        if (folder.isEmpty()) options.fileLibrary.clear();
        else options.dirLibrary.removeIf([&](const QDir &dir) { return dir.path() == folder; });
    }
    else
    {
        const QString path = item->data(0, PathRole).toString();
        options.fileLibrary.removeAll(path);
        if (!item->parent()->data(0, FolderRole).toString().isEmpty()) options.hiddenFiles << path;
    }
    options.isConfigModified = true;
    reload();
    emit message(tr("\"%1\" was removed from the library. Nothing was deleted from your disk.").arg(name), tr("Undo"), [=, this]() {
        options.dirLibrary = folders;
        options.fileLibrary = files;
        options.hiddenFiles = hidden;
        options.isConfigModified = true;
        reload();
    });
}
