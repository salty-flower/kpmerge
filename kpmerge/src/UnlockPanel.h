// File + password + key file inputs for one database.
#pragma once

#include <QGroupBox>

class QLineEdit;
class QPushButton;
class QWidget;

namespace kpmerge
{
    class UnlockPanel : public QGroupBox
    {
        Q_OBJECT
    public:
        explicit UnlockPanel(const QString& title, QWidget* parent = nullptr);

        QString path() const;
        void setPath(const QString& path);
        QString password() const;
        QString keyFile() const;
        // Wipe the password field after the key has been built.
        void clearSecrets();
        // Hide the credential fields when the other panel's credentials are reused.
        void setCredentialsVisible(bool visible);

    signals:
        void changed();

    private:
        QLineEdit* m_path;
        QLineEdit* m_password;
        QLineEdit* m_keyFile;
        QWidget* m_credentials;
    };
} // namespace kpmerge
