#pragma once

#include "core/CoreExport.h"
#include "formats/sff/SffDocument.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>

namespace OFS {

class CodeFile;
class Engine;
class SoundFile;
class SpriteFile;
class ProjectFile;

// An open project: a .def file and the files it refers to. Engines subclass it for their format.
class OFS_CORE_EXPORT Project : public QObject
{
    Q_OBJECT

public:
    Project(Engine* engine, const QString& filePath, QObject* parent = nullptr);
    ~Project() override;

    Engine* engine() const { return m_engine; }

    QString filePath() const { return m_filePath; }
    QString directory() const;

    // Made by Project > New or opened as a copy, and not saved yet.
    bool isMemoryOnly() const { return m_memoryOnly; }
    void openAsCopy();

    // The extracted folder is removed with the project. Nothing is saved back into the archive.
    QString archivePath() const { return m_archivePath; }
    void setArchive(const QString& archive, const QString& extractedFolder);
    bool isSingleFile() const { return m_singleFile; }

    QString suggestedPath(const ProjectFile* file) const;

    bool writeCopyTo(const QString& mainFile, QString* error = nullptr) const;
    QStringList allFiles() const;

    // [Info] name, else the file base name, else "Project 1", "Project 2"... for new projects.
    QString name() const { return m_name; }
    void setName(const QString& name);

    QString typeId() const { return m_typeId; }
    QString typeName() const;
    QString versionId() const { return m_versionId; }
    // False when the file does not state its engine version, so version checks are skipped.
    bool isVersionDeclared() const { return m_versionDeclared; }
    QString versionName() const;
    // Finer than versionId when an engine gives one (Ikemen GO builds after 1.0 are "ikemendev").
    QString syntaxVersion() const
    {
        return !m_versionDeclared ? QString() : m_syntaxVersion.isEmpty() ? m_versionId : m_syntaxVersion;
    }

    QStringList editorIds() const;

    QStringList editorFiles(const QString& editorId) const;
    // Every file the project lists, also for editors hidden because their files are missing.
    QStringList listedFiles() const;
    // Names in the project's files that can lead to another computer (see isUnsafeName()). They
    // weren't opened.
    QStringList refusedFiles() const { return m_refusedFiles; }

    const QList<ProjectFile*>& files() const { return m_files; }
    ProjectFile* file(const QString& path) const;
    CodeFile* codeFile(const QString& path, const QString& editorId, QString* error = nullptr);
    SpriteFile* spriteFile(const QString& path, const QString& editorId, QString* error = nullptr);
    SpriteFile* mainSpriteFile();
    CodeFile* addCodeFile(const QString& path, const QString& editorId, QString* error = nullptr);
    CodeFile* newCodeFile(const QString& placeholderPath, const QString& editorId);
    SpriteFile* addSpriteFile(const QString& path, const QString& editorId, QString* error = nullptr);
    SpriteFile* newSpriteFile(const QString& placeholderPath, const QString& editorId, Formats::SffVersion version);
    SoundFile* soundFile(const QString& path, const QString& editorId, QString* error = nullptr);
    SoundFile* addSoundFile(const QString& path, const QString& editorId, QString* error = nullptr);
    SoundFile* newSoundFile(const QString& placeholderPath, const QString& editorId);

    bool isModified() const;
    bool save(QString* error = nullptr);

Q_SIGNALS:
    void nameChanged();
    void modifiedChanged(bool modified);
    void filePathChanged();
    void fileAdded(OFS::ProjectFile* file);

protected:
    void setMemoryOnly(bool memoryOnly) { m_memoryOnly = memoryOnly; }
    void setSingleFile(bool singleFile) { m_singleFile = singleFile; }
    void addFile(ProjectFile* file) { adopt(file); }
    void setTypeId(const QString& id) { m_typeId = id; }
    void setVersionId(const QString& id) { m_versionId = id; }
    void setVersionDeclared(bool declared) { m_versionDeclared = declared; }
    void setSyntaxVersion(const QString& version) { m_syntaxVersion = version; }
    void setEditorIds(const QStringList& ids) { m_editorIds = ids; }
    void setEditorFiles(const QString& editorId, const QStringList& files);
    void setRefusedFiles(const QStringList& names) { m_refusedFiles = names; }

private:
    void adopt(ProjectFile* file);
    void definitionsSaved(const QString& path);

    Engine* m_engine;
    QString m_filePath;
    QString m_name;
    QString m_untitledName;
    bool m_memoryOnly = false;
    bool m_copy = false;
    bool m_singleFile = false;
    QString m_archivePath;
    QString m_extractedFolder;
    QString m_typeId;
    QString m_versionId;
    QString m_syntaxVersion;
    bool m_versionDeclared = true;
    QStringList m_editorIds;
    QHash<QString, QStringList> m_editorFiles;
    QStringList m_refusedFiles;
    QList<ProjectFile*> m_files;
};

} // namespace OFS
