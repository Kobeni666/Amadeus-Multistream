#pragma once

#include <cstdint>
#include <string>

#include <QWidget>

class QLabel;
class QListWidget;
class QPushButton;

namespace amadeus {

// "Vertical Scenes": list of vertical scenes, rename, and Linked Scenes.
class VerticalScenesDock : public QWidget {
	Q_OBJECT

public:
	explicit VerticalScenesDock(QWidget *parent = nullptr);
	~VerticalScenesDock() override;

private slots:
	void rebuild();
	void onAdd();
	void onRemove();
	void onRename();
	void onLink();
	void onCurrentRowChanged(int row);

private:
	std::string currentId() const;
	void updateButtons();

	QListWidget *list_ = nullptr;
	QLabel *links_ = nullptr;
	QPushButton *add_ = nullptr, *remove_ = nullptr, *rename_ = nullptr, *link_ = nullptr;
	uint64_t listener_ = 0;
	bool updating_ = false;
};

} // namespace amadeus
