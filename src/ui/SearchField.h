#pragma once

#include <QLineEdit>

namespace sp {

/// The search box: a glass on the left, a cross on the right once there is
/// something to clear.
class SearchField : public QLineEdit {
    Q_OBJECT
public:
    explicit SearchField(const QString &hint, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
};

} // namespace sp
