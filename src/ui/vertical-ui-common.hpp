#pragma once

#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSizePolicy>
#include <QString>

#include <obs-module.h>

namespace amadeus::ui {

inline QString tx(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

// Same dark look as the Multistream dock (scoped by objectName so nothing leaks into OBS).
inline const char *kVerticalStyle = R"(
#amadeusDock { background: #1f2024; }
#amadeusDock QLabel { background: transparent; color: #d2d3d9; }
#amadeusDock QLabel#hint { color: #8d8f99; font-size: 11px; }
#amadeusDock QLabel#offLabel { color: #6f717b; padding: 24px 12px; }
#amadeusDock QLabel#status { color: #8d8f99; font-size: 11px; }

#amadeusDock QPushButton, #amadeusDock QToolButton {
  background: #34353c; color: #e6e6ea; border: 1px solid #4a4b54; border-radius: 6px; padding: 4px 10px;
}
#amadeusDock QPushButton:hover, #amadeusDock QToolButton:hover { background: #3e3f47; }
#amadeusDock QPushButton:disabled, #amadeusDock QToolButton:disabled { background: #2d2e34; color: #6c6e78; }
#amadeusDock QToolButton::menu-indicator { image: none; }
#amadeusDock QPushButton#primaryButton {
  background: #2e7d4f; color: #ffffff; border: 1px solid #3a9962; font-weight: 600;
}
#amadeusDock QPushButton#primaryButton:hover { background: #37935d; }
#amadeusDock QPushButton#primaryButton:checked { background: #b8343d; border-color: #d04852; }
#amadeusDock QPushButton#primaryButton:checked:hover { background: #cc3f49; }
#amadeusDock QPushButton#primaryButton:disabled { background: #3a3b42; color: #7c7e88; border-color: #45464e; }

#amadeusDock QListWidget {
  background: #25262b; border: 1px solid #383940; border-radius: 6px; color: #e6e6ea; outline: none;
}
#amadeusDock QListWidget::item { padding: 5px 6px; border-radius: 4px; }
#amadeusDock QListWidget::item:selected { background: #3b4a7a; color: #ffffff; }
#amadeusDock QListWidget::item:hover:!selected { background: #2f3037; }
#amadeusDock QScrollBar:vertical { background: transparent; width: 8px; margin: 0; }
#amadeusDock QScrollBar::handle:vertical { background: #44454d; border-radius: 4px; min-height: 24px; }
#amadeusDock QScrollBar::add-line:vertical, #amadeusDock QScrollBar::sub-line:vertical { height: 0; }
)";

// Lets a dock shrink horizontally: buttons/labels/checkboxes stop demanding their text width
// (text is clipped instead) and combos/line edits/spin boxes get tiny minimums. Without this a
// dock whose widgets add up to 400+ px cannot be resized narrower, in any dock area or floating.
inline void makeShrinkable(QWidget *root)
{
	// Fixed-size widgets (icon buttons) keep their size: they must never be squeezed to a dot.
	auto isFixedWidth = [](const QWidget *w) { return w->minimumWidth() > 0 && w->minimumWidth() == w->maximumWidth(); };
	for (auto *w : root->findChildren<QPushButton *>())
		if (!isFixedWidth(w))
			w->setSizePolicy(QSizePolicy::Ignored, w->sizePolicy().verticalPolicy());
	for (auto *w : root->findChildren<QCheckBox *>())
		w->setSizePolicy(QSizePolicy::Ignored, w->sizePolicy().verticalPolicy());
	for (auto *w : root->findChildren<QLabel *>()) {
		w->setMinimumWidth(0);
		w->setSizePolicy(QSizePolicy::Ignored, w->sizePolicy().verticalPolicy());
	}
	for (auto *w : root->findChildren<QComboBox *>()) {
		w->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		w->setMinimumContentsLength(4);
	}
	for (auto *w : root->findChildren<QLineEdit *>())
		w->setMinimumWidth(30);
	for (auto *w : root->findChildren<QAbstractSpinBox *>())
		w->setMinimumWidth(40);
}

} // namespace amadeus::ui
