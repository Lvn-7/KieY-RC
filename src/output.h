#pragma once

#include "exporter.h"
#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QProgressBar;

class OutputDialog : public QDialog
{
    Q_OBJECT
  public:
    OutputDialog(const Media &, const Edit &, QWidget *parent);

  signals:
    void exported(QString path);

  protected:
    void reject() override;
    void mousePressEvent(QMouseEvent *) override;

  private:
    class Options;
    Media media;
    Edit edit;
    Exporter exporter;
    Options *current = nullptr;
    QWidget *form;
    QPushButton *go, *cancel, *folderButton;
    QLineEdit *filename;
    QLabel *suffix, *estimate;
    QProgressBar *progress;
    QString folder;

    void setFolder(const QString &path);
    void updateEstimate();
    void setBusy(bool busy);
    void start();
};
