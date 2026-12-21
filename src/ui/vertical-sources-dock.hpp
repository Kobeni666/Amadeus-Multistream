#pragma once

#include <cstdint>

#include <string>

#include <QString>
#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QPushButton;
class QToolButton;

namespace amadeus {

// "Vertical Sources": items of the active vertical scene (top of the list = drawn on top).
// Visibility (checkbox), lock, add/remove, reorder (buttons or drag and drop), numeric
// transform/crop and quick Fit / Fill / Stretch / Center.
class VerticalSourcesDock : public QWidget {
	Q_OBJECT

public:
	explicit VerticalSourcesDock(QWidget *parent = nullptr);
	~VerticalSourcesDock() override;

private slots:
	void rebuild();
	void syncSelection();
	void onRowChanged(int row);
	void onItemChanged(QListWidgetItem *item);
	void onRowsMoved();
	void onRemove();
	void onMove(int where); // 0 up, 1 down, 2 top, 3 bottom
	void onLock();
	void onTransform();
	void onProperties();
	void onFilters();
	void createSource(const std::string &typeId, const QString &displayName);
	void onArrange(int mode); // 0 fit, 1 fill, 2 stretch, 3 center

private:
	void fillAddMenu();
	int selectedIndex() const; // engine index of the current row, -1 if none
	int rowToIndex(int row) const;

	QListWidget *list_ = nullptr;
	QToolButton *add_ = nullptr;
	QToolButton *arrange_ = nullptr;
	QPushButton *remove_ = nullptr, *up_ = nullptr, *down_ = nullptr, *top_ = nullptr, *bottom_ = nullptr,
		    *lock_ = nullptr, *transform_ = nullptr, *properties_ = nullptr, *filters_ = nullptr;
	uint64_t listener_ = 0;
	bool updating_ = false;
};

} // namespace amadeus
