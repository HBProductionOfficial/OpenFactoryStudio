#pragma once

#include "core/code/CodeReference.h"

#include <QList>
#include <QObject>
#include <QString>

class QImage;

namespace OFS {

class AnimationPage;
class CodeEditor;
class ProjectView;
class SoundPage;
class SpritePage;

class CodeNavigator : public QObject
{
    Q_OBJECT

public:
    explicit CodeNavigator(ProjectView* view);

    void attach(CodeEditor* editor, const QString& fileType);

    // False when the project doesn't have it, after telling the user at the pointer.
    bool follow(const CodeReference& reference);
    void findReferences(const CodeReference& reference);
    // One undo step per file. The engine's common states are left alone.
    void renameState(const CodeReference& reference);
    void renameState(CodeEditor* editor);
    QString tooltip(const CodeReference& reference) const;

    void quickOpen(QWidget* window);
    // `line` is 0-based.
    bool goTo(const QString& filePath, int line);
    // `position` is the item's place in its file, from 0.
    bool showItem(const QString& editorId, const QString& filePath, int position);

    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    void back();
    void forward();

private:
    struct Place
    {
        QString editorId;
        QString filePath;
        int position = -1; // text position in a code file, else the current animation, sound or sprite
    };
    Place here() const;
    // Empty if the model file isn't there.
    QString modelFile(const CodeReference& reference) const;
    bool show(const Place& place);
    void leave(const Place& from);
    void tell(const QString& message) const;

    AnimationPage* animationPage(int number, int* index) const;
    SoundPage* soundPage(int group, int number, int* index) const;
    SpritePage* spritePage(int group, int number, int* index) const;
    QImage spriteImage(int group, int number) const;

    ProjectView* m_view;
    QList<Place> m_back;
    QList<Place> m_forward;
};

} // namespace OFS
