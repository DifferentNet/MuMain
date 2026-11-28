#include "Core/Platform/win32/CrashNoticeText.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace Core::Platform::CrashReport::Notice::Text
{
namespace
{

using Language::Code;
using Upload::DumpPart;
using Upload::Outcome;

constexpr std::wstring_view kIdPlaceholder = L"{id}";
constexpr std::wstring_view kReasonPlaceholder = L"{reason}";
constexpr std::wstring_view kFilesPlaceholder = L"{files}";
constexpr std::wstring_view kCodePlaceholder = L"{code}";
constexpr wchar_t kPlaceholderStart = L'{';
// After a button's name in the question's lines: "Send: ...", "送信：...".
constexpr wchar_t kLabelColon = L':';
constexpr wchar_t kWideLabelColon = L'：';
// A '&' in a button's label would underline the next letter instead of showing.
constexpr wchar_t kMnemonicMark = L'&';

// One language's texts. A text missing from a language, or a button line that doesn't start with its button's
// name, fails the build (the static_asserts below).
struct Texts
{
    std::wstring_view closed;      // the question's first line
    std::wstring_view notWritten;  // the whole window when the report could not be written
    std::wstring_view notFound;    // the whole window when the command line named no report of the game
    std::wstring_view gpuHint;     // after a lost GPU device
    std::wstring_view question;    // what sending means
    std::wstring_view send;        // Yes
    std::wstring_view sendLine;    // "<send>: what it does"
    std::wstring_view openFolder;  // No
    std::wstring_view openFolderLine;
    std::wstring_view close;       // Cancel
    std::wstring_view closeLine;
    std::wstring_view sending;     // while the report travels
    std::wstring_view sent;
    std::wstring_view sentWithNumber;  // {id}: the server's number of the report
    std::wstring_view dumpTooLarge;
    std::wstring_view dumpMissing;
    std::wstring_view notSent;  // {reason}: one of the reasons below; {files}: the report's two file names
    std::wstring_view reportUnreadable;
    std::wstring_view reportTooLarge;
    std::wstring_view badAddress;
    std::wstring_view serverUnreachable;
    std::wstring_view timedOut;
    std::wstring_view secureConnectionFailed;
    std::wstring_view rateLimited;  // 429 also when the server is busy with other uploads
    std::wstring_view receptionOff;
    std::wstring_view storageFull;
    std::wstring_view rejected;  // {code}: the HTTP status
    std::wstring_view networkError;
};

using Field = std::wstring_view Texts::*;

constexpr std::array<Field, 28> kFields = {
    &Texts::closed,         &Texts::notWritten,        &Texts::notFound,     &Texts::gpuHint,
    &Texts::question,       &Texts::send,              &Texts::sendLine,     &Texts::openFolder,
    &Texts::openFolderLine, &Texts::close,             &Texts::closeLine,    &Texts::sending,
    &Texts::sent,           &Texts::sentWithNumber,    &Texts::dumpTooLarge, &Texts::dumpMissing,
    &Texts::notSent,        &Texts::reportUnreadable,  &Texts::reportTooLarge, &Texts::badAddress,
    &Texts::serverUnreachable, &Texts::timedOut,       &Texts::secureConnectionFailed, &Texts::rateLimited,
    &Texts::receptionOff,   &Texts::storageFull,       &Texts::rejected,     &Texts::networkError,
};
constexpr bool EachFieldOnce()
{
    for (std::size_t i = 0; i < kFields.size(); ++i)
    {
        for (std::size_t j = i + 1; j < kFields.size(); ++j)
        {
            if (kFields[i] == kFields[j])
                return false;
        }
    }
    return true;
}
// As many different fields as Texts has: every one of them.
static_assert(EachFieldOnce(), "kFields must list each text of Texts once");
static_assert(sizeof(Texts) == kFields.size() * sizeof(std::wstring_view), "kFields must list every text of Texts");

struct Placeholder
{
    Field field;
    std::wstring_view name;
};

constexpr std::array<Placeholder, 4> kPlaceholders = {{
    {&Texts::sentWithNumber, kIdPlaceholder},
    {&Texts::notSent, kReasonPlaceholder},
    {&Texts::notSent, kFilesPlaceholder},
    {&Texts::rejected, kCodePlaceholder},
}};

constexpr Texts kEnglish = {
    .closed = L"MU Skynet closed because of an error.",
    .notWritten = L"MU Skynet closed because of an error. The crash report could not be written.",
    .notFound = L"MU Skynet closed because of an error. The crash report was not found.",
    .gpuHint = L"The graphics card stopped responding. Please update its driver.",
    .question = L"Send the report to the developers? It helps us find and fix the cause. It holds a description of "
                L"the error and a snapshot of the game's memory, which may contain your login details. It is kept "
                L"for 14 days and only admins can see it.",
    .send = L"Send",
    .sendLine = L"Send: send the report.",
    .openFolder = L"Open folder",
    .openFolderLine = L"Open folder: open the folder with the report, to send both files to an admin yourself in a "
                      L"private Discord message, not a public channel.",
    .close = L"Close",
    .closeLine = L"Close: close this window.",
    .sending = L"Sending the report to the developers…",
    .sent = L"The report has been sent, thank you!",
    .sentWithNumber = L"The report has been sent, thank you! Report number: {id}.",
    .dumpTooLarge = L"The memory snapshot is larger than 16 MB and was not sent; send it yourself if an admin asks.",
    .dumpMissing = L"There is no memory snapshot; only the description of the error was sent.",
    .notSent = L"The report could not be sent: {reason}.\n\nThe folder with the report opens after this window; "
               L"please send both files ({files}) to an admin in a private Discord message, not a public channel "
               L"(they may hold your login details).",
    .reportUnreadable = L"the report file can't be read",
    .reportTooLarge = L"the report is too large for the server",
    .badAddress = L"MU_CRASH_REPORT_URL is not an https address",
    .serverUnreachable = L"no connection to the server",
    .timedOut = L"the server did not answer in time",
    .secureConnectionFailed = L"the secure connection failed",
    .rateLimited = L"the server is busy right now or many reports came from your address recently; please try again "
                   L"later",
    .receptionOff = L"the server is not taking reports right now",
    .storageFull = L"the server has no room for more reports",
    .rejected = L"the server refused the report (code {code})",
    .networkError = L"network error",
};

constexpr Texts kRussian = {
    .closed = L"MU Skynet закрылась из-за ошибки.",
    .notWritten = L"MU Skynet закрылась из-за ошибки. Отчёт записать не удалось.",
    .notFound = L"MU Skynet закрылась из-за ошибки. Отчёт не найден.",
    .gpuHint = L"Видеокарта перестала отвечать. Обновите драйвер видеокарты.",
    .question = L"Отправить отчёт разработчикам? По нему мы найдём и исправим причину. Уйдут описание ошибки и "
                L"снимок памяти игры; в снимке могут оказаться данные вашего входа. Отчёт хранится 14 дней, его "
                L"видят только админы.",
    .send = L"Отправить",
    .sendLine = L"Отправить: отправить отчёт.",
    .openFolder = L"Открыть папку",
    .openFolderLine = L"Открыть папку: открыть папку с отчётом, чтобы самому прислать оба файла администратору в "
                      L"личные сообщения Discord, не в общий канал.",
    .close = L"Закрыть",
    .closeLine = L"Закрыть: закрыть окно.",
    .sending = L"Отправляем отчёт разработчикам…",
    .sent = L"Отчёт отправлен, спасибо!",
    .sentWithNumber = L"Отчёт отправлен, спасибо! Номер отчёта: {id}.",
    .dumpTooLarge = L"Снимок памяти больше 16 МБ и не отправлен: если администратор попросит, пришлите его сами.",
    .dumpMissing = L"Снимка памяти нет, ушло только описание ошибки.",
    .notSent = L"Не удалось отправить отчёт: {reason}.\n\nПосле этого окна откроется папка с отчётом. Пришлите оба "
               L"файла ({files}) администратору в личные сообщения Discord, не в общий канал: в них могут быть "
               L"данные вашего входа.",
    .reportUnreadable = L"файл отчёта не читается",
    .reportTooLarge = L"отчёт слишком большой для сервера",
    .badAddress = L"адрес в MU_CRASH_REPORT_URL не https",
    .serverUnreachable = L"нет связи с сервером",
    .timedOut = L"сервер не ответил вовремя",
    .secureConnectionFailed = L"не удалось установить защищённое соединение",
    .rateLimited = L"сервер сейчас занят или с вашего адреса недавно пришло много отчётов; попробуйте позже",
    .receptionOff = L"приём отчётов на сервере сейчас выключен",
    .storageFull = L"место для отчётов на сервере закончилось",
    .rejected = L"сервер отклонил отчёт (код {code})",
    .networkError = L"ошибка сети",
};

constexpr Texts kUkrainian = {
    .closed = L"MU Skynet закрилася через помилку.",
    .notWritten = L"MU Skynet закрилася через помилку. Не вдалося записати звіт.",
    .notFound = L"MU Skynet закрилася через помилку. Звіт не знайдено.",
    .gpuHint = L"Відеокарта перестала відповідати. Оновіть драйвер відеокарти.",
    .question = L"Надіслати звіт розробникам? За ним ми знайдемо й виправимо причину. Буде надіслано опис помилки "
                L"та знімок пам’яті гри; у знімку можуть опинитися дані вашого входу. Звіт зберігається 14 днів, "
                L"його бачать лише адміни.",
    .send = L"Надіслати",
    .sendLine = L"Надіслати: надіслати звіт.",
    .openFolder = L"Відкрити теку",
    .openFolderLine = L"Відкрити теку: відкрити теку зі звітом, щоб самому надіслати обидва файли адміністраторові "
                      L"в особисті повідомлення Discord, не в загальний канал.",
    .close = L"Закрити",
    .closeLine = L"Закрити: закрити вікно.",
    .sending = L"Надсилаємо звіт розробникам…",
    .sent = L"Звіт надіслано, дякуємо!",
    .sentWithNumber = L"Звіт надіслано, дякуємо! Номер звіту: {id}.",
    .dumpTooLarge = L"Знімок пам’яті більший за 16 МБ і не надісланий: якщо адміністратор попросить, надішліть "
                    L"його самі.",
    .dumpMissing = L"Знімка пам’яті немає, надіслано лише опис помилки.",
    .notSent = L"Не вдалося надіслати звіт: {reason}.\n\nПісля цього вікна відкриється тека зі звітом. Надішліть "
               L"обидва файли ({files}) адміністраторові в особисті повідомлення Discord, не в загальний канал: у "
               L"них можуть бути дані вашого входу.",
    .reportUnreadable = L"файл звіту не читається",
    .reportTooLarge = L"звіт завеликий для сервера",
    .badAddress = L"адреса в MU_CRASH_REPORT_URL не https",
    .serverUnreachable = L"немає зв’язку з сервером",
    .timedOut = L"сервер не відповів вчасно",
    .secureConnectionFailed = L"не вдалося встановити захищене з’єднання",
    .rateLimited = L"сервер зараз зайнятий або з вашої адреси нещодавно надійшло багато звітів; спробуйте пізніше",
    .receptionOff = L"приймання звітів на сервері зараз вимкнено",
    .storageFull = L"місце для звітів на сервері закінчилося",
    .rejected = L"сервер відхилив звіт (код {code})",
    .networkError = L"помилка мережі",
};

constexpr Texts kRomanian = {
    .closed = L"MU Skynet s-a închis din cauza unei erori.",
    .notWritten = L"MU Skynet s-a închis din cauza unei erori. Raportul nu a putut fi scris.",
    .notFound = L"MU Skynet s-a închis din cauza unei erori. Raportul nu a fost găsit.",
    .gpuHint = L"Placa video nu mai răspunde. Actualizează driverul plăcii video.",
    .question = L"Trimiți raportul dezvoltatorilor? Cu el găsim și reparăm cauza. Se trimit descrierea erorii și un "
                L"instantaneu al memoriei jocului; în instantaneu pot apărea datele tale de autentificare. Raportul "
                L"se păstrează 14 zile și îl văd doar adminii.",
    .send = L"Trimite",
    .sendLine = L"Trimite: trimite raportul.",
    .openFolder = L"Deschide folderul",
    .openFolderLine = L"Deschide folderul: deschide folderul cu raportul, ca să trimiți singur ambele fișiere unui "
                      L"admin în mesaj privat pe Discord, nu pe un canal public.",
    .close = L"Închide",
    .closeLine = L"Închide: închide fereastra.",
    .sending = L"Trimitem raportul dezvoltatorilor…",
    .sent = L"Raportul a fost trimis, mulțumim!",
    .sentWithNumber = L"Raportul a fost trimis, mulțumim! Numărul raportului: {id}.",
    .dumpTooLarge = L"Instantaneul memoriei are peste 16 MB și nu a fost trimis: dacă un admin îl cere, trimite-l "
                    L"singur.",
    .dumpMissing = L"Nu există instantaneu al memoriei, s-a trimis doar descrierea erorii.",
    .notSent = L"Raportul nu a putut fi trimis: {reason}.\n\nDupă această fereastră se deschide folderul cu raportul. "
               L"Trimite ambele fișiere ({files}) unui admin în mesaj privat pe Discord, nu pe un canal public: în "
               L"ele pot fi datele tale de autentificare.",
    .reportUnreadable = L"fișierul raportului nu poate fi citit",
    .reportTooLarge = L"raportul e prea mare pentru server",
    .badAddress = L"adresa din MU_CRASH_REPORT_URL nu e https",
    .serverUnreachable = L"nu există conexiune cu serverul",
    .timedOut = L"serverul nu a răspuns la timp",
    .secureConnectionFailed = L"conexiunea securizată nu a putut fi stabilită",
    .rateLimited = L"serverul e ocupat acum sau de la adresa ta au venit recent multe rapoarte; încearcă mai târziu",
    .receptionOff = L"serverul nu primește rapoarte acum",
    .storageFull = L"pe server nu mai e loc pentru rapoarte",
    .rejected = L"serverul a respins raportul (cod {code})",
    .networkError = L"eroare de rețea",
};

constexpr Texts kGerman = {
    .closed = L"MU Skynet wurde wegen eines Fehlers beendet.",
    .notWritten = L"MU Skynet wurde wegen eines Fehlers beendet. Der Fehlerbericht konnte nicht geschrieben werden.",
    .notFound = L"MU Skynet wurde wegen eines Fehlers beendet. Der Fehlerbericht wurde nicht gefunden.",
    .gpuHint = L"Die Grafikkarte reagiert nicht mehr. Bitte aktualisieren Sie den Grafiktreiber.",
    .question = L"Den Bericht an die Entwickler senden? Damit finden und beheben wir die Ursache. Gesendet werden "
                L"eine Beschreibung des Fehlers und ein Speicherabbild des Spiels, das Ihre Anmeldedaten enthalten "
                L"kann. Der Bericht wird 14 Tage aufbewahrt und ist nur für Admins sichtbar.",
    .send = L"Senden",
    .sendLine = L"Senden: den Bericht senden.",
    .openFolder = L"Ordner öffnen",
    .openFolderLine = L"Ordner öffnen: den Ordner mit dem Bericht öffnen, um beide Dateien selbst per "
                      L"Privatnachricht auf Discord an einen Admin zu schicken, nicht in einen öffentlichen Kanal.",
    .close = L"Schließen",
    .closeLine = L"Schließen: dieses Fenster schließen.",
    .sending = L"Der Bericht wird an die Entwickler gesendet…",
    .sent = L"Der Bericht wurde gesendet, danke!",
    .sentWithNumber = L"Der Bericht wurde gesendet, danke! Berichtsnummer: {id}.",
    .dumpTooLarge = L"Das Speicherabbild ist größer als 16 MB und wurde nicht gesendet; schicken Sie es selbst, wenn "
                    L"ein Admin danach fragt.",
    .dumpMissing = L"Es gibt kein Speicherabbild; nur die Beschreibung des Fehlers wurde gesendet.",
    .notSent = L"Der Bericht konnte nicht gesendet werden: {reason}.\n\nNach diesem Fenster öffnet sich der Ordner "
               L"mit dem Bericht. Schicken Sie beide Dateien ({files}) per Privatnachricht auf Discord an einen "
               L"Admin, nicht in einen öffentlichen Kanal: Darin können Ihre Anmeldedaten stehen.",
    .reportUnreadable = L"die Berichtsdatei lässt sich nicht lesen",
    .reportTooLarge = L"der Bericht ist zu groß für den Server",
    .badAddress = L"MU_CRASH_REPORT_URL ist keine https-Adresse",
    .serverUnreachable = L"keine Verbindung zum Server",
    .timedOut = L"der Server hat nicht rechtzeitig geantwortet",
    .secureConnectionFailed = L"die sichere Verbindung ist fehlgeschlagen",
    .rateLimited = L"der Server ist gerade ausgelastet oder von Ihrer Adresse kamen kürzlich viele Berichte; bitte "
                   L"versuchen Sie es später erneut",
    .receptionOff = L"der Server nimmt gerade keine Berichte an",
    .storageFull = L"auf dem Server ist kein Platz mehr für Berichte",
    .rejected = L"der Server hat den Bericht abgelehnt (Code {code})",
    .networkError = L"Netzwerkfehler",
};

// Latin American, as the site's /es.
constexpr Texts kSpanish = {
    .closed = L"MU Skynet se cerró por un error.",
    .notWritten = L"MU Skynet se cerró por un error. No se pudo escribir el reporte de error.",
    .notFound = L"MU Skynet se cerró por un error. No se encontró el reporte de error.",
    .gpuHint = L"La tarjeta de video dejó de responder. Actualiza su controlador.",
    .question = L"¿Enviar el reporte a los desarrolladores? Con él encontraremos y corregiremos la causa. Se envían "
                L"la descripción del error y una instantánea de la memoria del juego, que puede contener tus datos "
                L"de inicio de sesión. El reporte se guarda 14 días y solo lo ven los admins.",
    .send = L"Enviar",
    .sendLine = L"Enviar: enviar el reporte.",
    .openFolder = L"Abrir carpeta",
    .openFolderLine = L"Abrir carpeta: abrir la carpeta del reporte para que tú mismo envíes ambos archivos a un "
                      L"admin por mensaje privado de Discord, no en un canal público.",
    .close = L"Cerrar",
    .closeLine = L"Cerrar: cerrar esta ventana.",
    .sending = L"Enviando el reporte a los desarrolladores…",
    .sent = L"¡Reporte enviado, gracias!",
    .sentWithNumber = L"¡Reporte enviado, gracias! Número de reporte: {id}.",
    .dumpTooLarge = L"La instantánea de memoria pesa más de 16 MB y no se envió; envíala tú mismo si un admin te la "
                    L"pide.",
    .dumpMissing = L"No hay instantánea de memoria; solo se envió la descripción del error.",
    .notSent = L"No se pudo enviar el reporte: {reason}.\n\nDespués de esta ventana se abrirá la carpeta del "
               L"reporte. Envía ambos archivos ({files}) a un admin por mensaje privado de Discord, no en un canal "
               L"público: pueden contener tus datos de inicio de sesión.",
    .reportUnreadable = L"no se puede leer el archivo del reporte",
    .reportTooLarge = L"el reporte es demasiado grande para el servidor",
    .badAddress = L"MU_CRASH_REPORT_URL no es una dirección https",
    .serverUnreachable = L"no hay conexión con el servidor",
    .timedOut = L"el servidor no respondió a tiempo",
    .secureConnectionFailed = L"falló la conexión segura",
    .rateLimited = L"el servidor está ocupado ahora o llegaron muchos reportes desde tu dirección hace poco; "
                   L"inténtalo más tarde",
    .receptionOff = L"el servidor no está recibiendo reportes ahora",
    .storageFull = L"el servidor no tiene espacio para más reportes",
    .rejected = L"el servidor rechazó el reporte (código {code})",
    .networkError = L"error de red",
};

// Brazilian, as the site's /pt.
constexpr Texts kPortuguese = {
    .closed = L"O MU Skynet fechou por causa de um erro.",
    .notWritten = L"O MU Skynet fechou por causa de um erro. Não foi possível gravar o relatório de erro.",
    .notFound = L"O MU Skynet fechou por causa de um erro. O relatório de erro não foi encontrado.",
    .gpuHint = L"A placa de vídeo parou de responder. Atualize o driver da placa de vídeo.",
    .question = L"Enviar o relatório aos desenvolvedores? Com ele vamos encontrar e corrigir a causa. Serão enviados "
                L"a descrição do erro e um instantâneo da memória do jogo, que pode conter seus dados de login. O "
                L"relatório fica guardado por 14 dias e só os admins podem vê-lo.",
    .send = L"Enviar",
    .sendLine = L"Enviar: enviar o relatório.",
    .openFolder = L"Abrir pasta",
    .openFolderLine = L"Abrir pasta: abrir a pasta do relatório para você mesmo mandar os dois arquivos a um admin "
                      L"por mensagem privada no Discord, não em um canal público.",
    .close = L"Fechar",
    .closeLine = L"Fechar: fechar esta janela.",
    .sending = L"Enviando o relatório aos desenvolvedores…",
    .sent = L"Relatório enviado, obrigado!",
    .sentWithNumber = L"Relatório enviado, obrigado! Número do relatório: {id}.",
    .dumpTooLarge = L"O instantâneo da memória tem mais de 16 MB e não foi enviado; mande-o você mesmo se um admin "
                    L"pedir.",
    .dumpMissing = L"Não há instantâneo da memória; só a descrição do erro foi enviada.",
    .notSent = L"Não foi possível enviar o relatório: {reason}.\n\nDepois desta janela, a pasta do relatório será "
               L"aberta. Mande os dois arquivos ({files}) a um admin por mensagem privada no Discord, não em um canal "
               L"público: eles podem conter seus dados de login.",
    .reportUnreadable = L"o arquivo do relatório não pode ser lido",
    .reportTooLarge = L"o relatório é grande demais para o servidor",
    .badAddress = L"MU_CRASH_REPORT_URL não é um endereço https",
    .serverUnreachable = L"sem conexão com o servidor",
    .timedOut = L"o servidor não respondeu a tempo",
    .secureConnectionFailed = L"a conexão segura falhou",
    .rateLimited = L"o servidor está ocupado agora ou muitos relatórios vieram do seu endereço recentemente; tente "
                   L"de novo mais tarde",
    .receptionOff = L"o servidor não está recebendo relatórios agora",
    .storageFull = L"o servidor não tem mais espaço para relatórios",
    .rejected = L"o servidor recusou o relatório (código {code})",
    .networkError = L"erro de rede",
};

constexpr Texts kPolish = {
    .closed = L"Gra MU Skynet została zamknięta z powodu błędu.",
    .notWritten = L"Gra MU Skynet została zamknięta z powodu błędu. Nie udało się zapisać raportu.",
    .notFound = L"Gra MU Skynet została zamknięta z powodu błędu. Nie znaleziono raportu.",
    .gpuHint = L"Karta graficzna przestała odpowiadać. Zaktualizuj sterownik karty graficznej.",
    .question = L"Wysłać raport twórcom gry? Dzięki niemu znajdziemy i naprawimy przyczynę. Wysłany zostanie opis "
                L"błędu i zrzut pamięci gry; w zrzucie mogą się znaleźć Twoje dane logowania. Raport jest "
                L"przechowywany 14 dni i widzą go tylko admini.",
    .send = L"Wyślij",
    .sendLine = L"Wyślij: wyślij raport.",
    .openFolder = L"Otwórz folder",
    .openFolderLine = L"Otwórz folder: otwórz folder z raportem, aby samemu wysłać oba pliki administratorowi w "
                      L"prywatnej wiadomości na Discordzie, nie na publicznym kanale.",
    .close = L"Zamknij",
    .closeLine = L"Zamknij: zamknij to okno.",
    .sending = L"Wysyłamy raport twórcom gry…",
    .sent = L"Raport wysłany, dziękujemy!",
    .sentWithNumber = L"Raport wysłany, dziękujemy! Numer raportu: {id}.",
    .dumpTooLarge = L"Zrzut pamięci ma ponad 16 MB i nie został wysłany; jeśli administrator o niego poprosi, wyślij "
                    L"go sam.",
    .dumpMissing = L"Nie ma zrzutu pamięci; wysłano tylko opis błędu.",
    .notSent = L"Nie udało się wysłać raportu: {reason}.\n\nPo tym oknie otworzy się folder z raportem. Wyślij oba "
               L"pliki ({files}) administratorowi w prywatnej wiadomości na Discordzie, nie na publicznym kanale: "
               L"mogą zawierać Twoje dane logowania.",
    .reportUnreadable = L"nie można odczytać pliku raportu",
    .reportTooLarge = L"raport jest za duży dla serwera",
    .badAddress = L"MU_CRASH_REPORT_URL nie jest adresem https",
    .serverUnreachable = L"brak połączenia z serwerem",
    .timedOut = L"serwer nie odpowiedział na czas",
    .secureConnectionFailed = L"nie udało się nawiązać bezpiecznego połączenia",
    .rateLimited = L"serwer jest teraz zajęty albo z Twojego adresu przyszło ostatnio wiele raportów; spróbuj później",
    .receptionOff = L"serwer nie przyjmuje teraz raportów",
    .storageFull = L"na serwerze skończyło się miejsce na raporty",
    .rejected = L"serwer odrzucił raport (kod {code})",
    .networkError = L"błąd sieci",
};

constexpr Texts kIndonesian = {
    .closed = L"MU Skynet tertutup karena terjadi kesalahan.",
    .notWritten = L"MU Skynet tertutup karena terjadi kesalahan. Laporan tidak dapat ditulis.",
    .notFound = L"MU Skynet tertutup karena terjadi kesalahan. Laporan tidak ditemukan.",
    .gpuHint = L"Kartu grafis berhenti merespons. Perbarui driver kartu grafis Anda.",
    .question = L"Kirim laporan ke pengembang? Laporan ini membantu kami menemukan dan memperbaiki penyebabnya. Yang "
                L"dikirim adalah deskripsi kesalahan dan cuplikan memori game, yang mungkin berisi data login Anda. "
                L"Laporan disimpan selama 14 hari dan hanya bisa dilihat admin.",
    .send = L"Kirim",
    .sendLine = L"Kirim: kirim laporan.",
    .openFolder = L"Buka folder",
    .openFolderLine = L"Buka folder: buka folder laporan untuk mengirim sendiri kedua file ke admin lewat pesan "
                      L"pribadi di Discord, bukan di channel umum.",
    .close = L"Tutup",
    .closeLine = L"Tutup: tutup jendela ini.",
    .sending = L"Mengirim laporan ke pengembang…",
    .sent = L"Laporan terkirim, terima kasih!",
    .sentWithNumber = L"Laporan terkirim, terima kasih! Nomor laporan: {id}.",
    .dumpTooLarge = L"Cuplikan memori lebih dari 16 MB dan tidak dikirim; kirim sendiri jika admin memintanya.",
    .dumpMissing = L"Tidak ada cuplikan memori; hanya deskripsi kesalahan yang dikirim.",
    .notSent = L"Laporan tidak dapat dikirim: {reason}.\n\nSetelah jendela ini, folder laporan akan terbuka. Kirim "
               L"kedua file ({files}) ke admin lewat pesan pribadi di Discord, bukan di channel umum: file itu "
               L"mungkin berisi data login Anda.",
    .reportUnreadable = L"file laporan tidak dapat dibaca",
    .reportTooLarge = L"laporan terlalu besar untuk server",
    .badAddress = L"MU_CRASH_REPORT_URL bukan alamat https",
    .serverUnreachable = L"tidak ada koneksi ke server",
    .timedOut = L"server tidak menjawab tepat waktu",
    .secureConnectionFailed = L"koneksi aman gagal",
    .rateLimited = L"server sedang sibuk atau baru-baru ini banyak laporan datang dari alamat Anda; coba lagi nanti",
    .receptionOff = L"server sedang tidak menerima laporan",
    .storageFull = L"server tidak punya ruang lagi untuk laporan",
    .rejected = L"server menolak laporan (kode {code})",
    .networkError = L"kesalahan jaringan",
};

constexpr Texts kTagalog = {
    .closed = L"Nagsara ang MU Skynet dahil sa isang error.",
    .notWritten = L"Nagsara ang MU Skynet dahil sa isang error. Hindi naisulat ang ulat.",
    .notFound = L"Nagsara ang MU Skynet dahil sa isang error. Hindi nahanap ang ulat.",
    .gpuHint = L"Tumigil sa pagtugon ang graphics card. Paki-update ang driver nito.",
    .question = L"Ipadala ang ulat sa mga developer? Makakatulong ito sa amin na hanapin at ayusin ang sanhi. "
                L"Kasama rito ang paglalarawan ng error at isang snapshot ng memorya ng laro, na maaaring "
                L"naglalaman ng iyong login details. Itinatago ito nang 14 na araw at mga admin lang ang nakakakita "
                L"nito.",
    .send = L"Ipadala",
    .sendLine = L"Ipadala: ipadala ang ulat.",
    .openFolder = L"Buksan ang folder",
    .openFolderLine = L"Buksan ang folder: buksan ang folder ng ulat para ikaw mismo ang magpadala ng dalawang file "
                      L"sa isang admin sa private message sa Discord, hindi sa pampublikong channel.",
    .close = L"Isara",
    .closeLine = L"Isara: isara ang window na ito.",
    .sending = L"Ipinapadala ang ulat sa mga developer…",
    .sent = L"Naipadala ang ulat, salamat!",
    .sentWithNumber = L"Naipadala ang ulat, salamat! Numero ng ulat: {id}.",
    .dumpTooLarge = L"Mas malaki sa 16 MB ang snapshot ng memorya kaya hindi ito naipadala; ikaw mismo ang "
                    L"magpadala nito kung hihingin ng admin.",
    .dumpMissing = L"Walang snapshot ng memorya; ang paglalarawan lang ng error ang naipadala.",
    .notSent = L"Hindi naipadala ang ulat: {reason}.\n\nPagkatapos ng window na ito, bubukas ang folder ng ulat. "
               L"Ipadala ang dalawang file ({files}) sa isang admin sa private message sa Discord, hindi sa "
               L"pampublikong channel: maaaring naglalaman ang mga ito ng iyong login details.",
    .reportUnreadable = L"hindi mabasa ang file ng ulat",
    .reportTooLarge = L"masyadong malaki ang ulat para sa server",
    .badAddress = L"hindi https na address ang MU_CRASH_REPORT_URL",
    .serverUnreachable = L"walang koneksyon sa server",
    .timedOut = L"hindi sumagot ang server sa tamang oras",
    .secureConnectionFailed = L"nabigo ang secure na koneksyon",
    .rateLimited = L"abala ang server ngayon o maraming ulat ang dumating mula sa address mo kamakailan; subukan ulit "
                   L"mamaya",
    .receptionOff = L"hindi tumatanggap ng ulat ang server ngayon",
    .storageFull = L"wala nang espasyo sa server para sa mga ulat",
    .rejected = L"tinanggihan ng server ang ulat (code {code})",
    .networkError = L"error sa network",
};

constexpr Texts kJapanese = {
    .closed = L"MU Skynetはエラーのため終了しました。",
    .notWritten = L"MU Skynetはエラーのため終了しました。エラーレポートを書き込めませんでした。",
    .notFound = L"MU Skynetはエラーのため終了しました。エラーレポートが見つかりません。",
    .gpuHint = L"グラフィックカードが応答しなくなりました。グラフィックドライバーを更新してください。",
    .question = L"レポートを開発者に送信しますか？原因の特定と修正に役立ちます。送信されるのはエラーの説明とゲームの"
                L"メモリのスナップショットです。スナップショットにはログイン情報が含まれる場合があります。レポートは"
                L"14日間保存され、管理者だけが見ることができます。",
    .send = L"送信",
    .sendLine = L"送信：レポートを送信します。",
    .openFolder = L"フォルダーを開く",
    .openFolderLine = L"フォルダーを開く：レポートのフォルダーを開きます。両方のファイルを自分で管理者にDiscordの"
                      L"ダイレクトメッセージ（DM）で送ってください。公開チャンネルには送らないでください。",
    .close = L"閉じる",
    .closeLine = L"閉じる：このウィンドウを閉じます。",
    .sending = L"レポートを開発者に送信しています…",
    .sent = L"レポートを送信しました。ありがとうございます！",
    .sentWithNumber = L"レポートを送信しました。ありがとうございます！レポート番号：{id}",
    .dumpTooLarge = L"メモリのスナップショットは16 MBを超えるため送信されませんでした。管理者に求められたら、自分で"
                    L"送ってください。",
    .dumpMissing = L"メモリのスナップショットはありません。エラーの説明だけを送信しました。",
    .notSent = L"レポートを送信できませんでした：{reason}。\n\nこのウィンドウを閉じると、レポートのフォルダーが開きます。"
               L"両方のファイル（{files}）を管理者にDiscordのダイレクトメッセージ（DM）で送ってください。"
               L"公開チャンネルには送らないでください。ファイルにはログイン情報が含まれる場合があります。",
    .reportUnreadable = L"レポートファイルを読み込めません",
    .reportTooLarge = L"レポートがサーバーには大きすぎます",
    .badAddress = L"MU_CRASH_REPORT_URLがhttpsのアドレスではありません",
    .serverUnreachable = L"サーバーに接続できません",
    .timedOut = L"サーバーが時間内に応答しませんでした",
    .secureConnectionFailed = L"安全な接続を確立できませんでした",
    .rateLimited = L"サーバーが混み合っているか、最近お使いのアドレスから多くのレポートが届いています。しばらくして"
                   L"からもう一度お試しください",
    .receptionOff = L"サーバーは現在レポートを受け付けていません",
    .storageFull = L"サーバーにレポートを保存する空きがありません",
    .rejected = L"サーバーがレポートを拒否しました（コード {code}）",
    .networkError = L"ネットワークエラー",
};

// Traditional script, as the game's zh-TW.
constexpr Texts kChineseTraditional = {
    .closed = L"MU Skynet 因發生錯誤而關閉。",
    .notWritten = L"MU Skynet 因發生錯誤而關閉。無法寫入錯誤報告。",
    .notFound = L"MU Skynet 因發生錯誤而關閉。找不到錯誤報告。",
    .gpuHint = L"顯示卡已停止回應。請更新顯示卡驅動程式。",
    .question = L"要將報告傳送給開發者嗎？這能幫助我們找出並修正原因。傳送的內容包括錯誤說明和遊戲記憶體的快照，"
                L"快照中可能含有你的登入資料。報告會保存 14 天，只有管理員看得到。",
    .send = L"傳送",
    .sendLine = L"傳送：傳送報告。",
    .openFolder = L"開啟資料夾",
    .openFolderLine = L"開啟資料夾：開啟報告所在的資料夾，自行用 Discord 私人訊息把兩個檔案傳給管理員，不要發到"
                      L"公開頻道。",
    .close = L"關閉",
    .closeLine = L"關閉：關閉此視窗。",
    .sending = L"正在將報告傳送給開發者…",
    .sent = L"報告已傳送，謝謝！",
    .sentWithNumber = L"報告已傳送，謝謝！報告編號：{id}。",
    .dumpTooLarge = L"記憶體快照超過 16 MB，因此沒有傳送；如果管理員需要，請自行傳送。",
    .dumpMissing = L"沒有記憶體快照，只傳送了錯誤說明。",
    .notSent = L"無法傳送報告：{reason}。\n\n此視窗關閉後會開啟報告所在的資料夾。請用 Discord 私人訊息把兩個檔案"
               L"（{files}）傳給管理員，不要發到公開頻道：檔案中可能含有你的登入資料。",
    .reportUnreadable = L"無法讀取報告檔案",
    .reportTooLarge = L"報告太大，伺服器無法接收",
    .badAddress = L"MU_CRASH_REPORT_URL 不是 https 位址",
    .serverUnreachable = L"無法連線到伺服器",
    .timedOut = L"伺服器未及時回應",
    .secureConnectionFailed = L"無法建立安全連線",
    .rateLimited = L"伺服器目前忙碌中，或最近有許多報告來自你的位址；請稍後再試",
    .receptionOff = L"伺服器目前不接受報告",
    .storageFull = L"伺服器已沒有空間存放報告",
    .rejected = L"伺服器拒絕了報告（代碼 {code}）",
    .networkError = L"網路錯誤",
};

constexpr const Texts& For(Code language)
{
    switch (language)
    {
    case Code::German:
        return kGerman;
    case Code::Spanish:
        return kSpanish;
    case Code::Indonesian:
        return kIndonesian;
    case Code::Japanese:
        return kJapanese;
    case Code::Polish:
        return kPolish;
    case Code::Portuguese:
        return kPortuguese;
    case Code::Russian:
        return kRussian;
    case Code::Tagalog:
        return kTagalog;
    case Code::Ukrainian:
        return kUkrainian;
    case Code::ChineseTraditional:
        return kChineseTraditional;
    case Code::Romanian:
        return kRomanian;
    case Code::English:
    default:
        return kEnglish;
    }
}

constexpr std::size_t PlaceholderStarts(std::wstring_view text)
{
    std::size_t count = 0;
    for (const wchar_t c : text)
        count += c == kPlaceholderStart ? 1 : 0;
    return count;
}

constexpr std::size_t PlaceholdersOf(Field field)
{
    std::size_t count = 0;
    for (const Placeholder& placeholder : kPlaceholders)
        count += placeholder.field == field ? 1 : 0;
    return count;
}

// Every text there, and only the placeholders each one is filled with.
constexpr bool HasEveryText(const Texts& texts)
{
    for (const Field field : kFields)
    {
        const std::wstring_view text = texts.*field;
        if (text.empty() || PlaceholderStarts(text) != PlaceholdersOf(field))
            return false;
    }
    for (const Placeholder& placeholder : kPlaceholders)
    {
        if ((texts.*placeholder.field).find(placeholder.name) == std::wstring_view::npos)
            return false;
    }
    return true;
}

// "Send: send the report." for the button "Send".
constexpr bool NamesButton(std::wstring_view line, std::wstring_view label)
{
    if (label.find(kMnemonicMark) != std::wstring_view::npos || line.size() <= label.size() || !line.starts_with(label))
        return false;
    const wchar_t after = line[label.size()];
    return after == kLabelColon || after == kWideLabelColon;
}

constexpr bool Valid(const Texts& texts)
{
    return HasEveryText(texts) && NamesButton(texts.sendLine, texts.send) &&
           NamesButton(texts.openFolderLine, texts.openFolder) && NamesButton(texts.closeLine, texts.close);
}

constexpr bool EachLanguageHasItsOwnTexts()
{
    for (std::size_t i = 0; i < Language::kCount; ++i)
    {
        for (std::size_t j = i + 1; j < Language::kCount; ++j)
        {
            if (&For(static_cast<Code>(i)) == &For(static_cast<Code>(j)))
                return false;
        }
    }
    return true;
}

static_assert(EachLanguageHasItsOwnTexts(), "For() must name the texts of every language");
static_assert(Valid(kEnglish), "English: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kGerman), "German: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kSpanish), "Spanish: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kIndonesian), "Indonesian: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kJapanese), "Japanese: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kPolish), "Polish: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kPortuguese), "Portuguese: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kRussian), "Russian: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kTagalog), "Tagalog: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kUkrainian), "Ukrainian: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kChineseTraditional),
              "Chinese: a text is missing, or a button line doesn't start with the button");
static_assert(Valid(kRomanian), "Romanian: a text is missing, or a button line doesn't start with the button");

std::wstring Fill(std::wstring_view pattern, std::wstring_view placeholder, const std::wstring& value)
{
    std::wstring text(pattern);
    const std::size_t at = text.find(placeholder);
    if (at != std::wstring::npos)
        text.replace(at, placeholder.size(), value);
    return text;
}

std::wstring FileName(const std::wstring& path)
{
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring FolderOf(const std::wstring& path)
{
    const std::size_t slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? path : path.substr(0, slash);
}

std::wstring DumpName(const std::wstring& dumpPath)
{
    return dumpPath.empty() ? L"-" : FileName(dumpPath);
}

std::wstring FileNames(const std::wstring& textPath, const std::wstring& dumpPath)
{
    return FileName(textPath) + L", " + DumpName(dumpPath);
}

std::wstring ReasonOf(const Texts& texts, const Upload::Result& result)
{
    switch (result.outcome)
    {
    case Outcome::ReportUnreadable:
        return std::wstring(texts.reportUnreadable);
    case Outcome::ReportTooLarge:
        return std::wstring(texts.reportTooLarge);
    case Outcome::BadAddress:
        return std::wstring(texts.badAddress);
    case Outcome::ServerUnreachable:
        return std::wstring(texts.serverUnreachable);
    case Outcome::TimedOut:
        return std::wstring(texts.timedOut);
    case Outcome::SecureConnectionFailed:
        return std::wstring(texts.secureConnectionFailed);
    case Outcome::RateLimited:
        return std::wstring(texts.rateLimited);
    case Outcome::ReceptionOff:
        return std::wstring(texts.receptionOff);
    case Outcome::StorageFull:
        return std::wstring(texts.storageFull);
    case Outcome::Rejected:
        return Fill(texts.rejected, kCodePlaceholder, std::to_wstring(result.httpStatus));
    case Outcome::Sent:
    case Outcome::NetworkError:
    default:
        return std::wstring(texts.networkError);
    }
}

std::wstring_view DumpNote(const Texts& texts, DumpPart dump)
{
    if (dump == DumpPart::TooLarge)
        return texts.dumpTooLarge;
    if (dump == DumpPart::Missing)
        return texts.dumpMissing;
    return std::wstring_view();
}

} // namespace

std::wstring NotWritten(Code language)
{
    return std::wstring(For(language).notWritten);
}

std::wstring NotFound(Code language)
{
    return std::wstring(For(language).notFound);
}

std::wstring Question(Code language, const std::wstring& textPath, const std::wstring& dumpPath, bool gpuLost)
{
    const Texts& texts = For(language);
    std::wstring text = std::wstring(texts.closed) + L"\n\n";
    if (gpuLost)
        text += std::wstring(texts.gpuHint) + L"\n\n";
    text += std::wstring(texts.question) + L"\n\n";
    text += std::wstring(texts.sendLine) + L"\n" + std::wstring(texts.openFolderLine) + L"\n" +
            std::wstring(texts.closeLine) + L"\n\n";
    return text + FolderOf(textPath) + L"\n" + FileNames(textPath, dumpPath);
}

Buttons::Labels ButtonLabels(Code language)
{
    const Texts& texts = For(language);
    return {std::wstring(texts.send), std::wstring(texts.openFolder), std::wstring(texts.close)};
}

std::wstring Sending(Code language)
{
    return std::wstring(For(language).sending);
}

std::wstring Sent(Code language, const Upload::Result& result)
{
    const Texts& texts = For(language);
    const std::wstring id(result.id.begin(), result.id.end());  // the id is plain ASCII
    std::wstring text = id.empty() ? std::wstring(texts.sent) : Fill(texts.sentWithNumber, kIdPlaceholder, id);
    const std::wstring_view note = DumpNote(texts, result.dump);
    if (!note.empty())
        text += L"\n" + std::wstring(note);
    return text;
}

std::wstring NotSent(Code language, const Upload::Result& result, const std::wstring& textPath,
                     const std::wstring& dumpPath)
{
    const Texts& texts = For(language);
    const std::wstring reasonGiven = Fill(texts.notSent, kReasonPlaceholder, ReasonOf(texts, result));
    return Fill(reasonGiven, kFilesPlaceholder, FileNames(textPath, dumpPath));
}

} // namespace Core::Platform::CrashReport::Notice::Text
