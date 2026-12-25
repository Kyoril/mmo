// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// This file is UTF-8; the launcher and its tests are compiled with /utf-8 for it.

#include "launcher_strings.h"

#include "base/macros.h"

#include <array>
#include <atomic>

namespace mmo
{
	namespace
	{
		struct TextEntry
		{
			LauncherText id;
			const char* english;
			const char* german;
			const char* french;
			const char* russian;
		};

		constexpr std::array<TextEntry, static_cast<size_t>(LauncherText::Count)> Texts = { {
			{ LauncherText::TabHome, "Home", "Start", "Accueil", "Главная" },
			{ LauncherText::TabNews, "News", "Neuigkeiten", "Actualités", "Новости" },
			{ LauncherText::TabPatchNotes, "Patch Notes", "Patchnotes", "Mises à jour", "Обновления" },
			{ LauncherText::TabSettings, "Settings", "Einstellungen", "Paramètres", "Настройки" },
			{ LauncherText::HeroTitle, "ENTER THE WORLD OF ALESTIA", "BETRETET DIE WELT VON ALESTIA", "ENTREZ DANS LE MONDE D'ALESTIA", "ВОЙДИТЕ В МИР АЛЕСТИИ" },
			{ LauncherText::HeroSubtitle, "YOUR ADVENTURE AWAITS", "EUER ABENTEUER WARTET", "L'AVENTURE VOUS ATTEND", "ПРИКЛЮЧЕНИЯ ЖДУТ ВАС" },
			{ LauncherText::Play, "PLAY", "SPIELEN", "JOUER", "ИГРАТЬ" },
			{ LauncherText::DownloadPaused, "Download paused", "Download angehalten", "Téléchargement en pause", "Загрузка приостановлена" },
			{ LauncherText::Paused, "Paused", "Angehalten", "En pause", "Пауза" },
			{ LauncherText::Transfer, "TRANSFER", "DOWNLOAD", "TRANSFERT", "ЗАГРУЗКА" },
			{ LauncherText::LatestUpdate, "LATEST UPDATE", "NEUESTES UPDATE", "DERNIÈRE MISE À JOUR", "ПОСЛЕДНЕЕ ОБНОВЛЕНИЕ" },
			{ LauncherText::ReadFullPatchNotes, "Read full patch notes  >", "Alle Patchnotes lesen  >", "Lire toutes les notes  >", "Читать полностью  >" },
			{ LauncherText::BackToNews, "< Back to news", "< Zurück", "< Retour", "< Назад" },
			{ LauncherText::LatestNews, "Latest news", "Neuigkeiten", "Actualités", "Новости" },
			{ LauncherText::NewsSubtitle, "From the world of Alestia", "Aus der Welt von Alestia", "Des nouvelles du monde d'Alestia", "Вести из мира Алестии" },
			{ LauncherText::ReadArticle, "Read article  >", "Artikel lesen  >", "Lire l'article  >", "Читать статью  >" },
			{ LauncherText::Previous, "< Previous", "< Zurück", "< Précédent", "< Назад" },
			{ LauncherText::Next, "Next >", "Weiter >", "Suivant >", "Далее >" },
			{ LauncherText::Newer, "< Newer", "< Neuere", "< Récents", "< Новее" },
			{ LauncherText::Older, "Older >", "Ältere >", "Anciens >", "Старее >" },
			{ LauncherText::SettingsSubtitle, "Make yourself at home", "Macht es Euch bequem", "Faites comme chez vous", "Устраивайтесь поудобнее" },
			{ LauncherText::Installation, "Installation", "Installation", "Installation", "Установка" },
			{ LauncherText::OpenGameFolder, "Open game folder  >", "Spielordner öffnen  >", "Ouvrir le dossier du jeu  >", "Открыть папку игры  >" },
			{ LauncherText::RepairFiles, "Check and repair files", "Prüfen und reparieren", "Vérifier et réparer", "Проверить и исправить" },
			{ LauncherText::RepairFilesHint, "Rechecks installed files and downloads missing or changed files.", "Prüft die Spieldateien und lädt fehlende oder veränderte Dateien neu.", "Vérifie les fichiers et retélécharge ceux qui manquent ou ont changé.", "Проверяет файлы игры и заново загружает недостающие или изменённые." },
			{ LauncherText::RepairBusy, "Please wait until the current update finishes before checking your files again.", "Bitte wartet, bis das laufende Update fertig ist, bevor Ihr die Dateien erneut prüft.", "Veuillez attendre la fin de la mise à jour en cours avant de vérifier à nouveau vos fichiers.", "Дождитесь окончания текущего обновления, прежде чем проверять файлы снова." },
			{ LauncherText::Language, "Language", "Sprache", "Langue", "Язык" },
			{ LauncherText::LanguageHint, "The game follows at its next start.", "Das Spiel folgt beim nächsten Start.", "Le jeu suivra au prochain lancement.", "В игре — со следующего запуска." },
			{ LauncherText::LanguageSaveFailed, "Could not save the language for the game. Please check write permissions for the game folder.", "Die Sprache konnte nicht für das Spiel gespeichert werden. Bitte prüft die Schreibrechte des Spielordners.", "Impossible d'enregistrer la langue du jeu. Veuillez vérifier les droits d'écriture du dossier du jeu.", "Не удалось сохранить язык игры. Проверьте права на запись в папку игры." },
			{ LauncherText::LauncherBehavior, "Launcher behavior", "Verhalten des Launchers", "Comportement du lanceur", "Поведение лаунчера" },
			{ LauncherText::KeepOpen, "Keep the launcher open after starting the game", "Launcher nach dem Spielstart geöffnet lassen", "Garder le lanceur ouvert après le lancement du jeu", "Не закрывать лаунчер после запуска игры" },
			{ LauncherText::OpenLogs, "Open launcher logs  >", "Protokolle öffnen  >", "Ouvrir les journaux  >", "Открыть журналы  >" },
			{ LauncherText::Saved, "Saved", "Gespeichert", "Enregistré", "Сохранено" },
			{ LauncherText::SaveChanges, "Save changes", "Speichern", "Enregistrer", "Сохранить" },
			{ LauncherText::Cancel, "Cancel", "Abbrechen", "Annuler", "Отмена" },
			{ LauncherText::SaveFailed, "Could not save launcher settings. Please check write permissions for the game folder.", "Die Einstellungen konnten nicht gespeichert werden. Bitte prüft die Schreibrechte des Spielordners.", "Impossible d'enregistrer les paramètres. Veuillez vérifier les droits d'écriture du dossier du jeu.", "Не удалось сохранить настройки. Проверьте права на запись в папку игры." },
			{ LauncherText::ChooseLanguage, "Choose your language", "Wählt Eure Sprache", "Choisissez votre langue", "Выберите язык" },
			{ LauncherText::ChooseLanguageHint, "For the launcher and the game. You can change it later in the settings.", "Für Launcher und Spiel. Ihr könnt sie später in den Einstellungen ändern.", "Pour le lanceur et le jeu. Vous pourrez la changer dans les paramètres.", "Для лаунчера и игры. Язык можно изменить позже в настройках." },
			{ LauncherText::Continue, "CONTINUE", "WEITER", "CONTINUER", "ДАЛЕЕ" },
			{ LauncherText::CheckingGameFiles, "Checking game files...", "Spieldateien werden geprüft...", "Vérification des fichiers du jeu...", "Проверка файлов игры..." },
			{ LauncherText::CheckingLocalFiles, "Checking local files... ({0})", "Lokale Dateien werden geprüft... ({0})", "Vérification des fichiers locaux... ({0})", "Проверка локальных файлов... ({0})" },
			{ LauncherText::CheckingForUpdates, "Checking for updates...", "Suche nach Updates...", "Recherche de mises à jour...", "Поиск обновлений..." },
			{ LauncherText::Connecting, "Connecting to the update server...", "Verbindung zum Update-Server wird hergestellt...", "Connexion au serveur de mise à jour...", "Подключение к серверу обновлений..." },
			{ LauncherText::Updating, "Updating...", "Aktualisierung läuft...", "Mise à jour...", "Обновление..." },
			{ LauncherText::Downloading, "Downloading files: {0} / {1}", "Dateien werden geladen: {0} / {1}", "Téléchargement : {0} / {1}", "Загрузка файлов: {0} / {1}" },
			{ LauncherText::DownloadingWithSize, "Downloading files: {0} / {1}  ({2} / {3})", "Dateien werden geladen: {0} / {1}  ({2} / {3})", "Téléchargement : {0} / {1}  ({2} / {3})", "Загрузка файлов: {0} / {1}  ({2} / {3})" },
			{ LauncherText::MeasuringSpeed, "Measuring speed...", "Tempo wird gemessen...", "Mesure du débit...", "Измерение скорости..." },
			{ LauncherText::ConnectionRetry, "Connection problems - attempt {0} of {1}", "Verbindungsprobleme - Versuch {0} von {1}", "Problèmes de connexion - essai {0} sur {1}", "Проблемы со связью - попытка {0} из {1}" },
			{ LauncherText::UpdatingLauncher, "Updating the launcher...", "Der Launcher wird aktualisiert...", "Mise à jour du lanceur...", "Обновление лаунчера..." },
			{ LauncherText::UpToDate, "Game is up-to-date!", "Das Spiel ist auf dem neuesten Stand!", "Le jeu est à jour !", "Установлена последняя версия игры!" },
			{ LauncherText::UpdateFailed, "Update failed: {0}", "Update fehlgeschlagen: {0}", "Échec de la mise à jour : {0}", "Ошибка обновления: {0}" },
			{ LauncherText::UnknownUpdateError, "An unknown error occurred while updating.", "Beim Update ist ein unbekannter Fehler aufgetreten.", "Une erreur inconnue est survenue pendant la mise à jour.", "Во время обновления произошла неизвестная ошибка." },
			{ LauncherText::ServerUnreachable, "Could not reach the update server.", "Der Update-Server ist nicht erreichbar.", "Le serveur de mise à jour est injoignable.", "Сервер обновлений недоступен." },
			{ LauncherText::ServerUnreachableHint, "Please check your internet connection and restart the launcher.", "Bitte prüft Eure Internetverbindung und startet den Launcher neu.", "Vérifiez votre connexion internet et relancez le lanceur.", "Проверьте подключение к интернету и перезапустите лаунчер." },
			{ LauncherText::PreviewMode, "Preview mode - no files are being downloaded", "Vorschau - es werden keine Dateien geladen", "Aperçu - aucun fichier n'est téléchargé", "Предпросмотр - файлы не загружаются" },
			{ LauncherText::Kilobytes, "KB", "KB", "Ko", "КБ" },
			{ LauncherText::Megabytes, "MB", "MB", "Mo", "МБ" },
			{ LauncherText::Gigabytes, "GB", "GB", "Go", "ГБ" },
			{ LauncherText::Terabytes, "TB", "TB", "To", "ТБ" },
			{ LauncherText::PerSecond, "/s", "/s", "/s", "/с" },
			{ LauncherText::HourSuffix, "h", "h", "h", "ч" },
			{ LauncherText::MinuteSuffix, "m", "m", "min", "м" },
			{ LauncherText::SecondSuffix, "s", "s", "s", "с" },
			{ LauncherText::DecimalSeparator, ".", ",", ",", "," },
			{ LauncherText::ErrorTitle, "Error", "Fehler", "Erreur", "Ошибка" },
			{ LauncherText::LaunchFailed, "Failed to start the game client.", "Das Spiel konnte nicht gestartet werden.", "Impossible de lancer le jeu.", "Не удалось запустить игру." },
			{ LauncherText::WindowFailed, "Failed to create the launcher window.", "Das Fenster des Launchers konnte nicht erstellt werden.", "Impossible de créer la fenêtre du lanceur.", "Не удалось создать окно лаунчера." },
			{ LauncherText::MenuAbout, "About {0}", "Über {0}", "À propos de {0}", "О программе {0}" },
			{ LauncherText::MenuHide, "Hide {0}", "{0} ausblenden", "Masquer {0}", "Скрыть {0}" },
			{ LauncherText::MenuHideOthers, "Hide Others", "Andere ausblenden", "Masquer les autres", "Скрыть остальные" },
			{ LauncherText::MenuShowAll, "Show All", "Alle einblenden", "Tout afficher", "Показать все" },
			{ LauncherText::MenuQuit, "Quit {0}", "{0} beenden", "Quitter {0}", "Завершить {0}" },
			{ LauncherText::MenuWindow, "Window", "Fenster", "Fenêtre", "Окно" },
			{ LauncherText::MenuMinimize, "Minimize", "Im Dock ablegen", "Placer dans le Dock", "Свернуть" },
			{ LauncherText::MenuClose, "Close", "Schließen", "Fermer", "Закрыть" },
			{ LauncherText::MacCannotStartTitle, "Alestia Online cannot start from here", "Alestia Online kann von hier nicht starten", "Alestia Online ne peut pas démarrer d'ici", "Alestia Online нельзя запустить отсюда" },
			{ LauncherText::MacMoveToApplications,
				"macOS started Alestia Online from a temporary location. Move the Alestia Online folder to Applications and start the launcher from there.",
				"macOS hat Alestia Online von einem vorübergehenden Ort gestartet. Bewegt den Ordner Alestia Online in den Ordner Programme und startet den Launcher von dort.",
				"macOS a lancé Alestia Online depuis un emplacement temporaire. Déplacez le dossier Alestia Online dans Applications et lancez-le depuis cet endroit.",
				"macOS запустила Alestia Online из временной папки. Переместите папку Alestia Online в «Программы» и запустите лаунчер оттуда." },
			{ LauncherText::MacRestartFromApplications,
				"macOS started Alestia Online from a temporary location and it could not restart from its real one. Start the launcher again from the Alestia Online folder in Applications.",
				"macOS hat Alestia Online von einem vorübergehenden Ort gestartet, und ein Neustart vom richtigen Ort ist nicht gelungen. Startet den Launcher erneut aus dem Ordner Alestia Online in den Programmen.",
				"macOS a lancé Alestia Online depuis un emplacement temporaire et n'a pas pu le relancer depuis le bon. Relancez-le depuis le dossier Alestia Online dans Applications.",
				"macOS запустила Alestia Online из временной папки, и перезапуск из настоящей не удался. Запустите лаунчер снова из папки Alestia Online в «Программах»." },
			{ LauncherText::MacInstallFirstTitle, "Install Alestia Online first", "Installiert Alestia Online zuerst", "Installez d'abord Alestia Online", "Сначала установите Alestia Online" },
			{ LauncherText::MacInstallFirst,
				"Drag the Alestia Online folder to Applications, then start the launcher from there. The game is downloaded into that folder.",
				"Zieht den Ordner Alestia Online in den Ordner Programme und startet den Launcher von dort. Das Spiel wird in diesen Ordner geladen.",
				"Faites glisser le dossier Alestia Online dans Applications, puis lancez-le depuis cet endroit. Le jeu sera téléchargé dans ce dossier.",
				"Перетащите папку Alestia Online в «Программы» и запустите лаунчер оттуда. Игра загружается в эту папку." },
			{ LauncherText::EmbeddedNews,
				"From the development team\nAlestia Online\nA new home for your adventure.\n"
				"Welcome to the Alestia Online launcher. Browse the latest news and read update notes while your game downloads.\n\n"
				"## Stay informed\nNews and release notes appear here as they are published, independently of game updates.\n\n"
				"## Built for your adventure\nYour download continues when you change pages. Once the update is complete, select "
				"PLAY to enter Alestia.\n"
				"---\nExplore Alestia\nDiscover the world\nYour next adventure awaits.\n"
				"Discover a world of towns, forests and winding paths.\n\n"
				"## A world to explore\nThe launcher artwork offers an artistic glimpse of Alestia. It is promotional art, rather "
				"than an in-game screenshot.\n\n"
				"## Prepare for your journey\nKeep your game up to date before starting your next adventure. You can review "
				"published patch notes from the Patch Notes tab.\n"
				"---\nRead while you update\nLauncher guide\nNews and patch notes are always a click away.\n"
				"## Make the most of update time\nBrowse the News page or select a release in Patch Notes. Your update continues in "
				"the background.\n\n"
				"## Need to check your installation?\nAfter the updater finishes, open Settings and select Check and repair files. "
				"This verifies installed files against the update manifest.\n\n"
				"## Keyboard controls\nUse Tab and Shift+Tab to move between controls, Enter to activate, and the arrow or Page Up "
				"/ Page Down keys to scroll an article.\n",
				"Vom Entwicklerteam\nAlestia Online\nEin neues Zuhause für Euer Abenteuer.\n"
				"Willkommen im Launcher von Alestia Online. Stöbert in den Neuigkeiten und lest die Patchnotes, während Euer Spiel geladen wird.\n\n"
				"## Bleibt auf dem Laufenden\nNeuigkeiten und Patchnotes erscheinen hier, sobald sie veröffentlicht werden, unabhängig von Spielupdates.\n\n"
				"## Bereit für Euer Abenteuer\nDer Download läuft weiter, wenn Ihr die Seite wechselt. Sobald das Update fertig ist, "
				"betretet Ihr mit SPIELEN die Welt von Alestia.\n"
				"---\nErkundet Alestia\nEntdeckt die Welt\nEuer nächstes Abenteuer wartet.\n"
				"Entdeckt eine Welt voller Städte, Wälder und verschlungener Pfade.\n\n"
				"## Eine Welt zum Erkunden\nDie Bilder im Launcher geben einen künstlerischen Eindruck von Alestia. Es sind Illustrationen, "
				"keine Aufnahmen aus dem Spiel.\n\n"
				"## Bereitet Eure Reise vor\nHaltet Euer Spiel aktuell, bevor Ihr ins nächste Abenteuer aufbrecht. Alle Patchnotes "
				"findet Ihr auf der Seite Patchnotes.\n"
				"---\nLesen während des Updates\nLauncher-Hilfe\nNeuigkeiten und Patchnotes sind nur einen Klick entfernt.\n"
				"## Nutzt die Zeit\nStöbert in den Neuigkeiten oder wählt einen Patch aus. Das Update läuft im Hintergrund weiter.\n\n"
				"## Stimmt etwas mit der Installation nicht?\nÖffnet nach dem Update die Einstellungen und wählt Prüfen und reparieren. "
				"Damit werden alle installierten Dateien überprüft.\n\n"
				"## Bedienung mit der Tastatur\nMit Tab und Umschalt+Tab wechselt Ihr zwischen den Schaltflächen, mit Enter löst Ihr sie aus. "
				"Mit den Pfeiltasten oder Bild auf und Bild ab scrollt Ihr durch einen Artikel.\n",
				"De l'équipe de développement\nAlestia Online\nUn nouveau foyer pour votre aventure.\n"
				"Bienvenue dans le lanceur d'Alestia Online. Parcourez les actualités et les notes de mise à jour pendant le téléchargement du jeu.\n\n"
				"## Restez informés\nLes actualités et les notes de mise à jour paraissent ici dès leur publication, indépendamment des mises à jour du jeu.\n\n"
				"## Prêts pour l'aventure\nLe téléchargement continue quand vous changez de page. Une fois la mise à jour terminée, "
				"choisissez JOUER pour entrer dans Alestia.\n"
				"---\nExplorez Alestia\nDécouvrez le monde\nVotre prochaine aventure vous attend.\n"
				"Découvrez un monde de villes, de forêts et de chemins sinueux.\n\n"
				"## Un monde à explorer\nLes images du lanceur offrent un aperçu artistique d'Alestia. Ce sont des illustrations, "
				"pas des captures du jeu.\n\n"
				"## Préparez votre voyage\nGardez votre jeu à jour avant de repartir à l'aventure. Les notes publiées se trouvent "
				"sur la page Mises à jour.\n"
				"---\nLisez pendant la mise à jour\nGuide du lanceur\nLes actualités et les notes sont toujours à portée de clic.\n"
				"## Profitez de l'attente\nParcourez les actualités ou choisissez une version. La mise à jour continue en arrière-plan.\n\n"
				"## Un problème d'installation ?\nUne fois la mise à jour terminée, ouvrez les paramètres et choisissez Vérifier et réparer. "
				"Tous les fichiers installés seront contrôlés.\n\n"
				"## Au clavier\nTab et Maj+Tab passent d'un bouton à l'autre, Entrée les active. Les flèches et les touches "
				"Page précédente et Page suivante font défiler un article.\n",
				"От команды разработчиков\nAlestia Online\nНовый дом для ваших приключений.\n"
				"Добро пожаловать в лаунчер Alestia Online. Читайте новости и описания обновлений, пока загружается игра.\n\n"
				"## Будьте в курсе\nНовости и описания обновлений появляются здесь сразу после публикации, независимо от обновлений игры.\n\n"
				"## Готово к приключениям\nЗагрузка продолжается, когда вы меняете страницу. Когда обновление завершится, "
				"нажмите ИГРАТЬ, чтобы войти в мир Алестии.\n"
				"---\nИсследуйте Алестию\nОткройте для себя мир\nВас ждёт новое приключение.\n"
				"Откройте для себя мир городов, лесов и извилистых троп.\n\n"
				"## Мир для исследования\nИллюстрации лаунчера передают атмосферу Алестии. Это рисунки, а не снимки из игры.\n\n"
				"## Подготовьтесь к пути\nОбновите игру, прежде чем отправляться в новое приключение. Все описания обновлений "
				"собраны на странице «Обновления».\n"
				"---\nЧитайте во время обновления\nСправка по лаунчеру\nНовости и описания обновлений всегда под рукой.\n"
				"## Проведите время с пользой\nПросмотрите новости или выберите обновление. Загрузка продолжается в фоне.\n\n"
				"## Нужно проверить установку?\nПосле обновления откройте настройки и выберите «Проверить и исправить». "
				"Лаунчер проверит все установленные файлы.\n\n"
				"## Управление с клавиатуры\nTab и Shift+Tab переключают кнопки, Enter нажимает выбранную. Стрелки, Page Up "
				"и Page Down прокручивают статью.\n" },
			{ LauncherText::EmbeddedPatchNotes,
				"Launcher {0}\nCurrent build\nA clearer view of news and updates.\n"
				"## Highlights\n- The launcher speaks English, German, French and Russian.\n"
				"- Choose the language of the launcher and the game in the settings.\n\n"
				"## Launcher improvements\n- Read articles without interrupting downloads.\n"
				"- Browse release history and scroll through longer notes.\n"
				"- Use keyboard navigation to move between pages and controls.\n\n"
				"## Game release notes\nNo game release notes have been published with this build yet. This entry describes the "
				"launcher only.\n",
				"Launcher {0}\nAktuelle Version\nNeuigkeiten und Updates auf einen Blick.\n"
				"## Höhepunkte\n- Der Launcher spricht Deutsch, Englisch, Französisch und Russisch.\n"
				"- Die Sprache von Launcher und Spiel wählt Ihr in den Einstellungen.\n\n"
				"## Verbesserungen am Launcher\n- Lest Artikel, ohne den Download zu unterbrechen.\n"
				"- Blättert durch ältere Patches und scrollt durch längere Texte.\n"
				"- Wechselt mit der Tastatur zwischen Seiten und Schaltflächen.\n\n"
				"## Patchnotes zum Spiel\nMit dieser Version wurden noch keine Patchnotes zum Spiel veröffentlicht. Dieser Eintrag "
				"beschreibt nur den Launcher.\n",
				"Lanceur {0}\nVersion actuelle\nLes actualités et les mises à jour en un coup d'œil.\n"
				"## Points forts\n- Le lanceur parle français, anglais, allemand et russe.\n"
				"- Choisissez la langue du lanceur et du jeu dans les paramètres.\n\n"
				"## Améliorations du lanceur\n- Lisez des articles sans interrompre le téléchargement.\n"
				"- Parcourez l'historique des versions et faites défiler les longues notes.\n"
				"- Passez d'une page ou d'un bouton à l'autre au clavier.\n\n"
				"## Notes de mise à jour du jeu\nAucune note n'a encore été publiée avec cette version. Cette entrée ne décrit que "
				"le lanceur.\n",
				"Лаунчер {0}\nТекущая версия\nНовости и обновления как на ладони.\n"
				"## Главное\n- Лаунчер говорит на русском, английском, немецком и французском.\n"
				"- Язык лаунчера и игры выбирается в настройках.\n\n"
				"## Улучшения лаунчера\n- Читайте статьи, не прерывая загрузку.\n"
				"- Просматривайте прошлые обновления и прокручивайте длинные тексты.\n"
				"- Переключайте страницы и кнопки с клавиатуры.\n\n"
				"## Обновления игры\nДля этой версии описания обновлений игры ещё не опубликованы. Эта запись относится только "
				"к лаунчеру.\n" },
		} };

		constexpr bool isInOrder()
		{
			for (size_t i = 0; i < Texts.size(); ++i)
			{
				if (Texts[i].id != static_cast<LauncherText>(i))
				{
					return false;
				}
			}
			return true;
		}
		static_assert(isInOrder(), "The launcher texts must be in the order of LauncherText");

		std::atomic<LocaleIndex> s_language{ LocaleIndex::enUS };
	}

	void SetLauncherLanguage(const LocaleIndex language)
	{
		s_language = language;
	}

	LocaleIndex GetLauncherLanguage()
	{
		return s_language;
	}

	const char* GetLauncherText(const LauncherText id, const LocaleIndex language)
	{
		ASSERT(id < LauncherText::Count);
		const TextEntry& entry = Texts[static_cast<size_t>(id)];
		switch (language)
		{
		case LocaleIndex::deDE: return entry.german;
		case LocaleIndex::frFR: return entry.french;
		case LocaleIndex::ruRU: return entry.russian;
		default: return entry.english;
		}
	}

	const char* Tr(const LauncherText id)
	{
		return GetLauncherText(id, s_language);
	}

	std::string Tr(const LauncherText id, const std::vector<std::string>& arguments)
	{
		// One pass over the text, so braces inside an argument (an error message, say) stay as they are.
		const std::string text = Tr(id);
		std::string result;
		for (size_t i = 0; i < text.size(); ++i)
		{
			if (text[i] == '{' && i + 2 < text.size() && text[i + 2] == '}' && text[i + 1] >= '0' && text[i + 1] <= '9')
			{
				const size_t index = static_cast<size_t>(text[i + 1] - '0');
				if (index < arguments.size())
				{
					result += arguments[index];
					i += 2;
					continue;
				}
			}
			result += text[i];
		}
		return result;
	}

	const char* GetLanguageName(const LocaleIndex language)
	{
		switch (language)
		{
		case LocaleIndex::deDE: return "Deutsch";
		case LocaleIndex::frFR: return "Français";
		case LocaleIndex::ruRU: return "Русский";
		default: return "English";
		}
	}
}
