/*
 * ============================================================================
 * Program Name : EECS 348 Assignment 7 - Object-Oriented MySQL Query Program
 * Description  : Connects to the EECS MySQL server (mysql.eecs.ku.edu) with
 *                MySQL Connector/C++, drops and rebuilds the five university
 *                tables from Assignment7SQLTables.zip under new names that end
 *                in 7 (Student7, Faculty7, Course7, Offering7, Enrollment7),
 *                then runs the twelve assignment queries in order and prints
 *                each query's number, its text, and its results as a table.
 * Inputs       : - MySQL username (348f26_<KU online id>), typed at the prompt
 *                  or given as the first command-line argument. The database
 *                  has the same name as the username.
 *                - MySQL password, typed at the prompt (not shown on screen).
 *                - Table definitions and rows from Assignment7SQLTables.zip
 *                  (student.SQL, faculty.SQL, course.SQL, offering.SQL,
 *                  enrollment.SQL), built into this file.
 * Outputs      : A status line for each table that is built, then for each of
 *                the 12 queries: "<number>. <query text>" followed by the
 *                result table and its row count. Queries 10 and 12 also show
 *                how many rows the INSERT/UPDATE changed. Errors go to stderr.
 * Build        : g++ Assignment7.cpp -o Assignment7 -lmysqlcppconn
 * Run          : ./Assignment7   (or ./Assignment7 348f26_<KU online id>)
 * Collaborators: None
 * Other sources: - Claude Opus 5.5 (Anthropic), run through the Google
 *                  Antigravity CLI (agy): https://antigravity.google and
 *                  https://www.anthropic.com/claude . Its generated program
 *                  was the starting point; every block below says whether it
 *                  came from Claude, was changed by me, or was written by me.
 *                - Gemini 4 Neon (Google), same CLI, compared in the GenAI
 *                  analysis; the idea of reusing one Statement came from it.
 *                - MySQL Connector/C++ 1.1 Developer Guide:
 *                  https://dev.mysql.com/doc/connector-cpp/1.1/en/
 * Author       : Justin Whitaker
 * Creation Date: December 1, 2026
 * ============================================================================
 */

#include <mysql_driver.h>               // MySQL_Driver class and get_mysql_driver_instance()
#include <mysql_connection.h>           // the MySQL version of sql::Connection
#include <cppconn/statement.h>          // sql::Statement, used to send SQL text to the server
#include <cppconn/resultset.h>          // sql::ResultSet, the rows a SELECT sends back
#include <cppconn/resultset_metadata.h> // sql::ResultSetMetaData, for column counts and names
#include <cppconn/exception.h>          // sql::SQLException, thrown when the server reports an error

#include <iostream>                     // std::cout, std::cerr, std::cin
#include <memory>                       // std::unique_ptr, frees Connector objects automatically
#include <stdexcept>                    // std::runtime_error for input problems
#include <string>                       // std::string
#include <vector>                       // std::vector for headings, rows and lists of objects
#include <cstddef>                      // std::size_t
#include <termios.h>                    // terminal settings, used to hide the password while typing
#include <unistd.h>                     // STDIN_FILENO and isatty()

// ---------------------------------------------------------------------------
// Block: Credentials
// Source: Claude Opus 5.5 (unchanged apart from comments, which are mine).
// Holds one MySQL login. On the EECS server the database name is the same as
// the username, so getDatabase() hands back the username.
// ---------------------------------------------------------------------------
class Credentials {
public:
    Credentials(const std::string& user, const std::string& pass)  // build from a username and a password
        : username(user), password(pass) {}                         // copy both into the members

    const std::string& getUsername() const { return username; }    // the login name, e.g. 348f26_l367r860
    const std::string& getPassword() const { return password; }    // the password that was typed in
    const std::string& getDatabase() const { return username; }    // database to USE (same as the username)

private:
    std::string username;   // MySQL account name
    std::string password;   // MySQL password, only kept in memory while the program runs
};

// ---------------------------------------------------------------------------
// Block: CredentialPrompter
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: no longer glues "348f26_" onto whatever was typed (that turned a
// mistyped or different-term account name into a wrong one); stops with a
// clear message when the username or password cannot be read (for example at
// end of input) instead of trying to log in with an empty password; strips a
// stray '\r' from the password when input comes from a Windows-edited file.
// ---------------------------------------------------------------------------
class CredentialPrompter {
public:
    // Get the username (command line or prompt) and the hidden password.
    Credentials obtain(int argc, char* argv[]) const {
        std::string user;                                          // the username, filled in below
        if (argc > 1) {                                            // was a username given on the command line?
            user = argv[1];                                        // yes: use it
        } else {                                                   // no: ask for it
            std::cout << "Enter MySQL username (e.g. 348f26_l367r860): " << std::flush;  // show the prompt now
            if (!std::getline(std::cin, user)) {                   // read one line; false means input ended
                throw std::runtime_error("No MySQL username was entered.");  // stop with a clear message
            }
        }
        user = trim(user);                                         // drop spaces/newline characters around it
        if (user.empty()) {                                        // nothing left after trimming?
            throw std::runtime_error("A MySQL username is required.");  // cannot log in without one
        }
        std::string pass = readHidden("Enter MySQL password for " + user + ": ");  // read the password with echo off
        return Credentials(user, pass);                            // hand back both values together
    }

private:
    // Remove leading and trailing blanks, tabs, carriage returns and newlines.
    static std::string trim(const std::string& raw) {
        const std::string blanks = " \t\r\n";                      // characters counted as blank
        std::size_t first = raw.find_first_not_of(blanks);         // position of the first real character
        if (first == std::string::npos) {                          // the whole string was blank
            return "";                                             // so the result is empty
        }
        std::size_t last = raw.find_last_not_of(blanks);           // position of the last real character
        return raw.substr(first, last - first + 1);                // keep only the part between them
    }

    // Print a prompt, then read one line without echoing it to the screen.
    static std::string readHidden(const std::string& prompt) {
        std::cout << prompt << std::flush;                         // show the prompt before waiting for input
        termios oldSettings;                                       // copy of the terminal settings to restore later
        bool isTerminal = isatty(STDIN_FILENO) &&                  // only touch settings when input is a real terminal
                          tcgetattr(STDIN_FILENO, &oldSettings) == 0;  // and the current settings could be read
        if (isTerminal) {                                          // a person is typing at a terminal
            termios noEcho = oldSettings;                          // start from the current settings
            noEcho.c_lflag &= ~static_cast<tcflag_t>(ECHO);        // switch off echo so the password stays hidden
            tcsetattr(STDIN_FILENO, TCSANOW, &noEcho);             // apply the change right away
        }
        std::string value;                                         // the password, filled in by getline
        bool gotLine = static_cast<bool>(std::getline(std::cin, value));  // read it and remember if that worked
        if (isTerminal) {                                          // put the terminal back the way it was
            tcsetattr(STDIN_FILENO, TCSANOW, &oldSettings);        // echo is on again
        }
        std::cout << std::endl;                                    // the Enter key was not echoed, so end the line here
        if (!gotLine) {                                            // input ended before a password arrived
            throw std::runtime_error("No MySQL password was entered.");  // stop instead of sending an empty password
        }
        if (!value.empty() && value[value.size() - 1] == '\r') {   // line ended with a Windows carriage return?
            value.erase(value.size() - 1);                         // remove it so it is not sent as part of the password
        }
        return value;                                              // the password as typed
    }
};

// ---------------------------------------------------------------------------
// Block: ResultTable
// Source: Claude Opus 5.5 (unchanged apart from comments, which are mine).
// Keeps a copy of one query result (column headings plus rows of text) and
// prints it as a boxed table whose columns are as wide as their longest value.
// The rows have to be stored first because the widths are only known after
// every value has been seen.
// ---------------------------------------------------------------------------
class ResultTable {
public:
    void addHeading(const std::string& heading) { headings.push_back(heading); }  // add one column name
    void addRow(const std::vector<std::string>& row) { rows.push_back(row); }     // add one row of values

    // Print the borders, headings, rows and a "(n rows)" line.
    void print(std::ostream& out) const {
        std::vector<std::size_t> widths = columnWidths();          // how wide each column must be
        printBorder(out, widths);                                  // +-----+ line above the headings
        printLine(out, headings, widths);                          // | heading | heading | line
        printBorder(out, widths);                                  // +-----+ line under the headings
        for (std::size_t r = 0; r < rows.size(); ++r) {            // go through the data rows in order
            printLine(out, rows[r], widths);                       // print each one
        }
        if (!rows.empty()) {                                       // only close the box when it has rows
            printBorder(out, widths);                              // +-----+ line under the last row
        }
        out << "(" << rows.size()                                  // how many rows the query returned
            << (rows.size() == 1 ? " row)" : " rows)") << std::endl;  // singular or plural wording
    }

private:
    std::vector<std::string> headings;              // column names in result order
    std::vector<std::vector<std::string> > rows;    // every row, each value stored as text

    // Width of each column = length of its longest heading or value.
    std::vector<std::size_t> columnWidths() const {
        std::vector<std::size_t> widths(headings.size(), 0);       // one width per column, starting at zero
        for (std::size_t c = 0; c < headings.size(); ++c) {        // the headings count too
            widths[c] = headings[c].size();                        // start each width at its heading length
        }
        for (std::size_t r = 0; r < rows.size(); ++r) {            // check every row
            for (std::size_t c = 0; c < rows[r].size() && c < widths.size(); ++c) {  // and every value in it
                if (rows[r][c].size() > widths[c]) {               // is this value longer than the width so far?
                    widths[c] = rows[r][c].size();                 // then the column must grow to fit it
                }
            }
        }
        return widths;                                             // final width for every column
    }

    // Print a line like +------+-----+ using the column widths.
    void printBorder(std::ostream& out, const std::vector<std::size_t>& widths) const {
        out << "+";                                                // left corner
        for (std::size_t c = 0; c < widths.size(); ++c) {          // one segment per column
            out << std::string(widths[c] + 2, '-') << "+";         // dashes cover the value plus a space each side
        }
        out << std::endl;                                          // finish the border line
    }

    // Print a line like | value | value | with each value padded on the right.
    void printLine(std::ostream& out, const std::vector<std::string>& cells,
                   const std::vector<std::size_t>& widths) const {
        out << "|";                                                // left edge
        for (std::size_t c = 0; c < widths.size(); ++c) {          // one cell per column
            std::string cell = (c < cells.size()) ? cells[c] : ""; // the value, or blank if the row is short
            out << " " << cell                                     // a space, then the value
                << std::string(widths[c] - cell.size(), ' ')       // spaces to fill the rest of the column
                << " |";                                           // a space and the column divider
        }
        out << std::endl;                                          // finish the row
    }
};

// ---------------------------------------------------------------------------
// Block: DatabaseConnection
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: creates ONE sql::Statement right after connecting and reuses it for
// every DROP, CREATE, INSERT, UPDATE and SELECT (Claude made a new Statement
// for each of its ~99 calls; the reuse idea came from Gemini 4 Neon's
// executeBatch). The ResultSet is still read completely and freed inside
// executeQuery, so no ResultSet ever outlives its Statement.
// ---------------------------------------------------------------------------
class DatabaseConnection {
public:
    explicit DatabaseConnection(const std::string& url) : hostUrl(url) {}  // remember which server to use

    // Log in, select the user's database and create the shared Statement.
    void open(const Credentials& credentials) {
        sql::mysql::MySQL_Driver* driver = sql::mysql::get_mysql_driver_instance();  // Connector's single driver object (never deleted by us)
        connection.reset(driver->connect(hostUrl,                  // open a session on the server
                                         credentials.getUsername(),  // with this username
                                         credentials.getPassword()));  // and this password
        connection->setSchema(credentials.getDatabase());          // same as typing USE <database>
        statement.reset(connection->createStatement());            // one Statement object for the whole run
    }

    // Run SQL that returns no rows (DROP, CREATE, INSERT, UPDATE).
    // Returns how many rows the server says were changed.
    int executeUpdate(const std::string& sqlText) {
        return statement->executeUpdate(sqlText);                  // send it and pass back the changed-row count
    }

    // Run a SELECT and copy its headings and rows into a ResultTable.
    ResultTable executeQuery(const std::string& sqlText) {
        std::unique_ptr<sql::ResultSet> rs(statement->executeQuery(sqlText));  // run it; rs is freed when this method ends
        sql::ResultSetMetaData* meta = rs->getMetaData();          // column information (owned by rs, so not deleted here)
        unsigned int columnCount = meta->getColumnCount();         // how many columns the result has
        ResultTable table;                                         // the copy that will be printed
        for (unsigned int c = 1; c <= columnCount; ++c) {          // Connector numbers columns from 1
            table.addHeading(meta->getColumnLabel(c).asStdString());  // label = alias if the query gave one
        }
        while (rs->next()) {                                       // move to the next row until there are none left
            std::vector<std::string> row;                          // text of the current row
            for (unsigned int c = 1; c <= columnCount; ++c) {      // each column of that row
                if (rs->isNull(c)) {                               // an SQL NULL has no text value
                    row.push_back("NULL");                         // so show the word NULL
                } else {                                           // any other value
                    row.push_back(rs->getString(c).asStdString()); // read it as text
                }
            }
            table.addRow(row);                                     // keep the finished row
        }
        return table;                                              // rs is released here, before the Statement
    }

private:
    std::string hostUrl;                          // server address, e.g. tcp://mysql.eecs.ku.edu:3306
    std::unique_ptr<sql::Connection> connection;  // the open session; closed automatically at the end
    std::unique_ptr<sql::Statement> statement;    // the single reused Statement (declared after connection,
                                                  // so it is destroyed before the connection is)
};

// ---------------------------------------------------------------------------
// Block: TableDefinition
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: holds ONE multi-row INSERT per table instead of a list of
// one-row INSERTs, and prints the row count the server reports rather than
// the number of strings in a list.
// ---------------------------------------------------------------------------
class TableDefinition {
public:
    TableDefinition(const std::string& tableName,                  // e.g. Student7
                    const std::string& createStatement,            // the CREATE TABLE text
                    const std::string& insertStatement)            // one INSERT that adds every row
        : name(tableName), createSql(createStatement), insertSql(insertStatement) {}  // store all three

    // Drop the old copy (if any), create the table, and load all its rows.
    void rebuild(DatabaseConnection& db) const {
        db.executeUpdate("DROP TABLE IF EXISTS " + name);          // remove the table from a previous run
        db.executeUpdate(createSql);                               // create it empty
        int inserted = db.executeUpdate(insertSql);                // add every row in a single statement
        std::cout << "  " << name << ": created, "                 // report the table name
                  << inserted << " rows inserted" << std::endl;    // and how many rows the server stored
    }

private:
    std::string name;       // table name
    std::string createSql;  // CREATE TABLE statement
    std::string insertSql;  // multi-row INSERT statement
};

// ---------------------------------------------------------------------------
// Block: DatabaseInitializer
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: the table data is rewritten as one multi-row INSERT per table
// (5 INSERT statements instead of 75). Column lists, values and data types
// are copied exactly from the five .SQL files in Assignment7SQLTables.zip;
// only the table names gain a 7.
// ---------------------------------------------------------------------------
class DatabaseInitializer {
public:
    DatabaseInitializer() {                                        // build the list of five tables
        tables.push_back(makeStudent());                           // Student7
        tables.push_back(makeFaculty());                           // Faculty7
        tables.push_back(makeCourse());                            // Course7
        tables.push_back(makeOffering());                          // Offering7
        tables.push_back(makeEnrollment());                        // Enrollment7
    }

    // Rebuild every table so each run starts from the original data.
    void rebuildAll(DatabaseConnection& db) const {
        std::cout << "Creating and loading tables..." << std::endl;  // heading for the status lines
        for (std::size_t i = 0; i < tables.size(); ++i) {          // each of the five tables in turn
            tables[i].rebuild(db);                                 // drop, create and load it
        }
        std::cout << std::endl;                                    // blank line before query 1
    }

private:
    std::vector<TableDefinition> tables;   // the five tables in load order

    // Student7: from student.SQL (11 rows).
    static TableDefinition makeStudent() {
        return TableDefinition("Student7",                         // table name
            "CREATE TABLE Student7 (StdNo CHAR(11), StdFirstName VARCHAR(50), StdLastName VARCHAR(50), "
            "StdCity VARCHAR(50), StdState CHAR(2), StdZip CHAR(10), StdMajor CHAR(6), StdClass CHAR(6), "
            "StdGPA DECIMAL(3,2) DEFAULT 0, PRIMARY KEY (StdNo))",  // same columns and types as student.SQL
            "INSERT INTO Student7 (StdNo, StdFirstName, StdLastName, StdCity, StdState, StdMajor, StdClass, StdGPA, StdZip) VALUES "
            "('123-45-6789', 'HOMER', 'WELLS', 'SEATTLE', 'WA', 'IS', 'FR', 3.00, '98121-1111'), "
            "('124-56-7890', 'BOB', 'NORBERT', 'BOTHELL', 'WA', 'FIN', 'JR', 2.70, '98011-2121'), "
            "('234-56-7890', 'CANDY', 'KENDALL', 'TACOMA', 'WA', 'ACCT', 'JR', 3.50, '99042-3321'), "
            "('345-67-8901', 'WALLY', 'KENDALL', 'SEATTLE', 'WA', 'IS', 'SR', 2.80, '98123-1141'), "
            "('456-78-9012', 'JOE', 'ESTRADA', 'SEATTLE', 'WA', 'FIN', 'SR', 3.20, '98121-2333'), "
            "('567-89-0123', 'MARIAH', 'DODGE', 'SEATTLE', 'WA', 'IS', 'JR', 3.60, '98114-0021'), "
            "('678-90-1234', 'TESS', 'DODGE', 'REDMOND', 'WA', 'ACCT', 'SO', 3.30, '98116-2344'), "
            "('789-01-2345', 'ROBERTO', 'MORALES', 'SEATTLE', 'WA', 'FIN', 'JR', 2.50, '98121-2212'), "
            "('876-54-3210', 'CRISTOPHER', 'COLAN', 'SEATTLE', 'WA', 'IS', 'SR', 4.00, '98114-1332'), "
            "('890-12-3456', 'LUKE', 'BRAZZI', 'SEATTLE', 'WA', 'IS', 'SR', 2.20, '98116-0021'), "
            "('901-23-4567', 'WILLIAM', 'PILGRIM', 'BOTHELL', 'WA', 'IS', 'SO', 3.80, '98113-1885')");  // all 11 students
    }

    // Faculty7: from faculty.SQL (6 rows).
    static TableDefinition makeFaculty() {
        return TableDefinition("Faculty7",                         // table name
            "CREATE TABLE Faculty7 (FacNo CHAR(11), FacFirstName VARCHAR(30), FacLastName VARCHAR(30), "
            "FacCity VARCHAR(30), FacState CHAR(2), FacDept CHAR(10), FacRank CHAR(4), FacSalary DECIMAL(10,2), "
            "FacSupervisor CHAR(11), FacHireDate DATE, FacZipCode CHAR(10), PRIMARY KEY (FacNo))",  // same as faculty.SQL
            "INSERT INTO Faculty7 (FacNo, FacFirstName, FacLastName, FacCity, FacState, FacDept, FacRank, FacSalary, "
            "FacSupervisor, FacHireDate, FacZipCode) VALUES "
            "('543-21-0987', 'VICTORIA', 'EMMANUEL', 'BOTHELL', 'WA', 'MS', 'PROF', 120000.0, NULL, '2008-04-15', '98011-2242'), "
            "('765-43-2109', 'NICKI', 'MACON', 'BELLEVUE', 'WA', 'FIN', 'PROF', 65000.00, NULL, '2009-04-11', '98015-9945'), "
            "('654-32-1098', 'LEONARD', 'FIBON', 'SEATTLE', 'WA', 'MS', 'ASSC', 70000.00, '543-21-0987', '2006-05-01', '98121-0094'), "
            "('098-76-5432', 'LEONARD', 'VINCE', 'SEATTLE', 'WA', 'MS', 'ASST', 35000.00, '654-32-1098', '2007-04-10', '98111-9921'), "
            "('876-54-3210', 'CRISTOPHER', 'COLAN', 'SEATTLE', 'WA', 'MS', 'ASST', 40000.00, '654-32-1098', '2011-03-01', '98114-1332'), "
            "('987-65-4321', 'JULIA', 'MILLS', 'SEATTLE', 'WA', 'FIN', 'ASSC', 75000.00, '765-43-2109', '2012-03-15', '98114-9954')");  // all 6 professors
    }

    // Course7: from course.SQL (7 rows).
    static TableDefinition makeCourse() {
        return TableDefinition("Course7",                          // table name
            "CREATE TABLE Course7 (CourseNo CHAR(6), CrsDesc VARCHAR(50), CrsUnits INTEGER, PRIMARY KEY (CourseNo))",  // same as course.SQL
            "INSERT INTO Course7 (CourseNo, CrsDesc, CrsUnits) VALUES "
            "('FIN300', 'FUNDAMENTALS OF FINANCE', 4), "
            "('FIN450', 'PRINCIPLES OF INVESTMENTS', 4), "
            "('FIN480', 'CORPORATE FINANCE', 4), "
            "('IS320', 'FUNDAMENTALS OF BUSINESS PROGRAMMING', 4), "
            "('IS460', 'SYSTEMS ANALYSIS', 4), "
            "('IS470', 'BUSINESS DATA COMMUNICATIONS', 4), "
            "('IS480', 'FUNDAMENTALS OF DATABASE MANAGEMENT', 4)");  // all 7 courses
    }

    // Offering7: from offering.SQL (13 rows).
    static TableDefinition makeOffering() {
        return TableDefinition("Offering7",                        // table name
            "CREATE TABLE Offering7 (OfferNo INTEGER, CourseNo CHAR(6), OffTerm CHAR(6), OffYear INTEGER, "
            "OffLocation VARCHAR(30), OffTime VARCHAR(10), FacNo CHAR(11), OffDays CHAR(6) DEFAULT 'MW', "
            "PRIMARY KEY (OfferNo))",                              // same as offering.SQL
            "INSERT INTO Offering7 (OfferNo, CourseNo, OffTerm, OffYear, OffLocation, OffTime, FacNo, OffDays) VALUES "
            "(1111, 'IS320', 'SUMMER', 2020, 'BLM302', '10:30:00', NULL, 'MW'), "
            "(1234, 'IS320', 'FALL', 2019, 'BLM302', '10:30:00', '098-76-5432', 'MW'), "
            "(2222, 'IS460', 'SUMMER', 2019, 'BLM412', '13:30:00', NULL, 'TTH'), "
            "(3333, 'IS320', 'SPRING', 2020, 'BLM214', '08:30:00', '098-76-5432', 'MW'), "
            "(4321, 'IS320', 'FALL', 2019, 'BLM214', '15:30:00', '098-76-5432', 'TTH'), "
            "(4444, 'IS320', 'WINTER', 2020, 'BLM302', '15:30:00', '543-21-0987', 'TTH'), "
            "(5555, 'FIN300', 'WINTER', 2020, 'BLM207', '08:30:00', '765-43-2109', 'MW'), "
            "(5678, 'IS480', 'WINTER', 2020, 'BLM302', '10:30:00', '987-65-4321', 'MW'), "
            "(5679, 'IS480', 'SPRING', 2020, 'BLM412', '15:30:00', '876-54-3210', 'TTH'), "
            "(6666, 'FIN450', 'WINTER', 2020, 'BLM212', '10:30:00', '987-65-4321', 'TTH'), "
            "(7777, 'FIN480', 'SPRING', 2020, 'BLM305', '13:30:00', '765-43-2109', 'MW'), "
            "(8888, 'IS320', 'SUMMER', 2020, 'BLM405', '13:30:00', '654-32-1098', 'MW'), "
            "(9876, 'IS460', 'SPRING', 2020, 'BLM307', '13:30:00', '654-32-1098', 'TTH')");  // all 13 offerings
    }

    // Enrollment7: from enrollment.SQL (38 rows).
    static TableDefinition makeEnrollment() {
        return TableDefinition("Enrollment7",                      // table name
            "CREATE TABLE Enrollment7 (OfferNo INTEGER, StdNo CHAR(11), EnrGrade DECIMAL(3,2), "
            "PRIMARY KEY (OfferNo, StdNo))",                       // same as enrollment.SQL
            "INSERT INTO Enrollment7 (OfferNo, StdNo, EnrGrade) VALUES "
            "(1234, '123-45-6789', 3.30), (1234, '234-56-7890', 3.50), (1234, '345-67-8901', 3.20), "
            "(1234, '456-78-9012', 3.10), (1234, '567-89-0123', 3.80), (1234, '678-90-1234', 3.40), "
            "(4321, '123-45-6789', 3.50), (4321, '124-56-7890', 3.20), (4321, '789-01-2345', 3.50), "
            "(4321, '876-54-3210', 3.10), (4321, '890-12-3456', 3.40), (4321, '901-23-4567', 3.10), "
            "(5555, '123-45-6789', 3.20), (5555, '124-56-7890', 2.70), "
            "(5678, '123-45-6789', 3.20), (5678, '234-56-7890', 2.80), (5678, '345-67-8901', 3.30), "
            "(5678, '456-78-9012', 3.40), (5678, '567-89-0123', 2.60), "
            "(5679, '123-45-6789', 2.00), (5679, '124-56-7890', 3.70), (5679, '678-90-1234', 3.30), "
            "(5679, '789-01-2345', 3.80), (5679, '890-12-3456', 2.90), (5679, '901-23-4567', 3.10), "
            "(6666, '234-56-7890', 3.10), (6666, '567-89-0123', 3.60), "
            "(7777, '876-54-3210', 3.40), (7777, '890-12-3456', 3.70), (7777, '901-23-4567', 3.40), "
            "(9876, '124-56-7890', 3.50), (9876, '234-56-7890', 3.20), (9876, '345-67-8901', 3.20), "
            "(9876, '456-78-9012', 3.40), (9876, '567-89-0123', 2.60), (9876, '678-90-1234', 3.30), "
            "(9876, '901-23-4567', 4.00), (1111, '901-23-4567', 0.00)");  // all 38 enrollments
    }
};

// ---------------------------------------------------------------------------
// Block: QueryTask
// Source: Claude Opus 5.5 (unchanged apart from comments, which are mine).
// One numbered assignment query: the text printed above it, any INSERT or
// UPDATE that has to run first, and the SELECT whose result is shown.
// ---------------------------------------------------------------------------
class QueryTask {
public:
    QueryTask(int queryNumber, const std::string& queryText, const std::string& selectStatement)  // number, text, SELECT
        : number(queryNumber), text(queryText), selectSql(selectStatement) {}  // store them

    // Add an INSERT/UPDATE to run before the SELECT. Returns *this so it can be chained.
    QueryTask& before(const std::string& modificationStatement) {
        modifications.push_back(modificationStatement);            // keep it in run order
        return *this;                                              // lets the caller write task.before(...)
    }

    // Print "<n>. <text>", run any changes, then run and print the SELECT.
    void run(DatabaseConnection& db, std::ostream& out) const {
        out << number << ". " << text << std::endl;                // the required heading line
        for (std::size_t i = 0; i < modifications.size(); ++i) {   // each INSERT/UPDATE for this query
            int affected = db.executeUpdate(modifications[i]);     // run it and get the changed-row count
            out << "(" << affected                                 // show that count
                << (affected == 1 ? " row affected)" : " rows affected)") << std::endl;  // singular or plural
        }
        ResultTable result = db.executeQuery(selectSql);           // run the SELECT and copy its result
        result.print(out);                                         // print it as a table
        out << std::endl;                                          // blank line before the next query
    }

private:
    int number;                               // query number, 1 to 12
    std::string text;                         // query wording from the assignment
    std::string selectSql;                    // SELECT whose result is printed
    std::vector<std::string> modifications;   // INSERT/UPDATE statements run first
};

// ---------------------------------------------------------------------------
// Block: QueryCatalog
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: query 12 now finds Bob Norbert by his primary key StdNo as well as
// his name, so it updates exactly his row even if another student shared the
// name; queries 3 and 5 are sorted by last name so their row order does not
// depend on how the server happens to store the rows.
// The query wording printed for each number is copied from the assignment.
// ---------------------------------------------------------------------------
class QueryCatalog {
public:
    QueryCatalog() {                                               // build all twelve queries in order
        // Query 1: every column for students whose major is IS.
        tasks.push_back(QueryTask(1,
            "Retrieve all student information for those whose major is 'IS' from the Student table.",
            "SELECT * FROM Student7 WHERE StdMajor = 'IS'"));

        // Query 2: group Enrollment7 rows by student; keep students with more than 2 rows.
        tasks.push_back(QueryTask(2,
            "Retrieve the student numbers (StdNo) of students who have enrolled in more than two courses from the Enrollment table.",
            "SELECT StdNo FROM Enrollment7 GROUP BY StdNo HAVING COUNT(*) > 2 ORDER BY StdNo"));

        // Query 3: hired in 2010 or earlier = more than 15 years by 2025 (the assignment's own rule).
        tasks.push_back(QueryTask(3,
            "List the first and last names of all professors from the Faculty table who have been employed for more than 15 years as of 2025, including those hired in 2010 or earlier.",
            "SELECT FacFirstName, FacLastName FROM Faculty7 WHERE YEAR(FacHireDate) <= 2010 "
            "ORDER BY FacLastName, FacFirstName"));

        // Query 4: Summer 2020 offerings; DISTINCT lists IS320 once even though it was offered twice.
        tasks.push_back(QueryTask(4,
            "Retrieve all course numbers from the Offering table that were offered in Summer 2020.",
            "SELECT DISTINCT CourseNo FROM Offering7 WHERE OffTerm = 'SUMMER' AND OffYear = 2020"));

        // Query 5: FacZipCode holds ZIP+4 values (98114-1332), so match the first five digits.
        tasks.push_back(QueryTask(5,
            "List the first and last names of all professors from the Faculty table who live in Zip code 98114.",
            "SELECT FacFirstName, FacLastName FROM Faculty7 WHERE FacZipCode LIKE '98114%' "
            "ORDER BY FacLastName, FacFirstName"));

        // Query 6: the highest GPA that is still below the overall highest GPA.
        tasks.push_back(QueryTask(6,
            "Retrieve the second-highest GPA from the Student table.",
            "SELECT MAX(StdGPA) AS SecondHighestGPA FROM Student7 "
            "WHERE StdGPA < (SELECT MAX(StdGPA) FROM Student7)"));

        // Query 7: people whose first AND last name are in both tables (a join, since MySQL 5.7 has no INTERSECT).
        tasks.push_back(QueryTask(7,
            "Retrieve the first and last names of individuals who appear in both the Student and Faculty tables.",
            "SELECT DISTINCT S.StdFirstName AS FirstName, S.StdLastName AS LastName "
            "FROM Student7 S INNER JOIN Faculty7 F "
            "ON S.StdFirstName = F.FacFirstName AND S.StdLastName = F.FacLastName"));

        // Query 8: LEFT JOIN keeps students with no enrollments; COUNT(E.OfferNo) gives them 0.
        tasks.push_back(QueryTask(8,
            "Retrieve the student number (StdNo), first and last names, and the number of selected courses from the Student and Enrollment tables.",
            "SELECT S.StdNo, S.StdFirstName, S.StdLastName, COUNT(E.OfferNo) AS NumCourses "
            "FROM Student7 S LEFT JOIN Enrollment7 E ON S.StdNo = E.StdNo "
            "GROUP BY S.StdNo, S.StdFirstName, S.StdLastName ORDER BY S.StdNo"));

        // Query 9: highest salary first, keep the first three rows.
        tasks.push_back(QueryTask(9,
            "Retrieve the first and last names of professors, along with their salaries, for the top three highest-paid professors from the Faculty table.",
            "SELECT FacFirstName, FacLastName, FacSalary FROM Faculty7 ORDER BY FacSalary DESC LIMIT 3"));

        // Query 10: add ALICE SMITH (junior = JR, major CS), then show the whole Student7 table.
        tasks.push_back(QueryTask(10,
            "Insert a junior CS student named ALICE SMITH from TOPEKA, KS, Zip 66610-1234, with student number 888-88-8888 and a GPA of 3.85 into the Student table. Then display the updated table using SELECT * FROM Student.",
            "SELECT * FROM Student7")
            .before("INSERT INTO Student7 (StdNo, StdFirstName, StdLastName, StdCity, StdState, StdZip, "
                    "StdMajor, StdClass, StdGPA) VALUES ('888-88-8888', 'ALICE', 'SMITH', 'TOPEKA', 'KS', "
                    "'66610-1234', 'CS', 'JR', 3.85)"));

        // Query 11: students with no matching Enrollment7 row (after query 10 this is ALICE SMITH).
        tasks.push_back(QueryTask(11,
            "Retrieve all student information from the Student table for students who do not have any enrollment records in the Enrollment table.",
            "SELECT * FROM Student7 S WHERE NOT EXISTS "
            "(SELECT 1 FROM Enrollment7 E WHERE E.StdNo = S.StdNo)"));

        // Query 12: move Bob Norbert (StdNo 124-56-7890) to Overland Park. The assignment gives no
        // zip code, so 66210 (an Overland Park zip) is used; StdState also becomes KS because he left WA.
        tasks.push_back(QueryTask(12,
            "Student BOB NORBERT has moved to Overland Park, Kansas (KS). Update the StdCity and StdZip fields in the Student table to reflect this change, and then display the updated table using SELECT * FROM Student.",
            "SELECT * FROM Student7")
            .before("UPDATE Student7 SET StdCity = 'OVERLAND PARK', StdState = 'KS', StdZip = '66210' "
                    "WHERE StdNo = '124-56-7890' AND StdFirstName = 'BOB' AND StdLastName = 'NORBERT'"));
    }

    // Run the twelve queries in order and print each one.
    void runAll(DatabaseConnection& db, std::ostream& out) const {
        for (std::size_t i = 0; i < tasks.size(); ++i) {           // queries 1 through 12
            tasks[i].run(db, out);                                 // heading, any changes, then the result table
        }
    }

private:
    std::vector<QueryTask> tasks;   // the twelve queries in assignment order
};

// ---------------------------------------------------------------------------
// Block: Assignment7App
// Source: Claude Opus 5.5, changed by Justin Whitaker.
// Changes: the server address is a named constant, and the table builder is
// a local object so its SQL text is freed before the queries start.
// ---------------------------------------------------------------------------
class Assignment7App {
public:
    Assignment7App() : database(SERVER_URL) {}                     // point the connection at the EECS server

    // Run the whole program and return the exit status (0 = success).
    int run(int argc, char* argv[]) {
        try {                                                      // any failure below jumps to a catch block
            Credentials credentials = prompter.obtain(argc, argv); // username and hidden password
            database.open(credentials);                            // log in and USE the user's database
            std::cout << "Connected to " << SERVER_URL << ", database "
                      << credentials.getDatabase() << "." << std::endl << std::endl;  // confirm the login worked
            {                                                      // inner scope: initializer only lives here
                DatabaseInitializer initializer;                   // the five table definitions
                initializer.rebuildAll(database);                  // drop, create and load the tables
            }                                                      // initializer and its SQL text are freed here
            queries.runAll(database, std::cout);                   // queries 1-12 with their result tables
            return 0;                                              // everything worked
        } catch (const sql::SQLException& e) {                     // the server rejected a login or a statement
            std::cerr << "MySQL error: " << e.what()               // the server's message
                      << " (MySQL error code " << e.getErrorCode() // its numeric error code
                      << ", SQLState " << e.getSQLState() << ")" << std::endl;  // and the standard SQL state
            return 1;                                              // report failure to the shell
        } catch (const std::exception& e) {                        // input problems and anything else
            std::cerr << "Error: " << e.what() << std::endl;       // print what went wrong
            return 1;                                              // report failure to the shell
        }
    }

private:
    static const char* const SERVER_URL;  // address of the EECS MySQL server
    CredentialPrompter prompter;          // reads the username and password
    DatabaseConnection database;          // the open connection and its Statement
    QueryCatalog queries;                 // the twelve queries
};

const char* const Assignment7App::SERVER_URL = "tcp://mysql.eecs.ku.edu:3306";  // EECS MySQL host, default MySQL port

// ---------------------------------------------------------------------------
// Block: main
// Source: Claude Opus 5.5 (unchanged apart from comments, which are mine).
// ---------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    Assignment7App app;                   // create the program object
    return app.run(argc, argv);           // run it and pass its exit status back to the shell
}
