/*
 * Program: EECS 348 Assignment 8
 * Description: MySQL Facade to run 12 queries.
 * Inputs: MySQL password entered at runtime. course.csv, enrollment.csv,
 *         faculty.csv, offering.csv, and student.csv.
 * Outputs: Table load counts, query descriptions and result tables, and the
 *          affected-row counts for INSERT and UPDATE. Errors go to stderr.
 * Collaborators: Justin Whitaker wrote the Assignment 7 code I started from.
 * Other sources: Claude Opus 5.5 and Codex Sol 6.2. Justin's original credits Claude Opus 5.5
 *                and Gemini 4 Neon.
 * Author: Francis Tryban
 * Creation date: December 10, 2026
 */

// MySQL headers (course handout and Codex).
#include <mysql_driver.h> // get the MySQL driver
#include <mysql_connection.h> // connection to the server
#include <cppconn/statement.h> // send SQL commands
#include <cppconn/resultset.h> // rows we get back
#include <cppconn/resultset_metadata.h> // column names and count
#include <cppconn/exception.h> // MySQL errors

// C++ and terminal headers (Codex).
#include <cstddef>
#include <cstdint>
#include <fstream> // read the CSV files
#include <iostream> // print to the screen and read input
#include <memory> // clean up the MySQL objects
#include <stdexcept>
#include <string>
#include <utility> // move rows into the grid
#include <vector> // lists for the rows and widths
#include <termios.h> // hide the password when you type
#include <unistd.h> // check if input is a terminal

// ---------------------------------------------------------------------------
// PasswordPrompt
// From Justin's code, adapted by Codex.
class PasswordPrompt {
public:
    std::string read() const {
        std::cout << "Enter MySQL password for 348f26_f969t007: " << std::flush; // show this before waiting for input
        termios savedSettings;
        bool echoDisabled = false;

        // If we are in a terminal, save the settings and hide what we type.
        if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &savedSettings) == 0) {
            termios hiddenSettings = savedSettings;
            hiddenSettings.c_lflag &= ~static_cast<tcflag_t>(ECHO);
            echoDisabled = tcsetattr(STDIN_FILENO, TCSANOW, &hiddenSettings) == 0;
        }

        // Read the password and put the old terminal settings back.
        std::string password;
        const bool readPassword = static_cast<bool>(std::getline(std::cin, password));
        if (echoDisabled) {
            tcsetattr(STDIN_FILENO, TCSANOW, &savedSettings); // put the old terminal settings back
        }
        std::cout << '\n';
        if (!readPassword) {
            throw std::runtime_error("No MySQL password was entered.");
        }
        if (!password.empty() && password.back() == '\r') {
            password.pop_back(); // drop the extra CR from Windows line endings
        }
        return password;
    }
};

// ---------------------------------------------------------------------------
// ResultTable
// Read all the values so we know how wide to make each column.
// From Justin's printer, changed with Codex.
class ResultTable {
public:
    void addHeading(const std::string& heading) { headings.push_back(heading); }
    void addRow(std::vector<std::string>&& row) { rows.push_back(std::move(row)); }

    // Use the border above and below the headings.
    // Then print each row on its own line and close the table.
    void print(std::ostream& out) const {
        std::vector<std::size_t> widths = columnWidths();
        const std::string border = makeBorder(widths); // make the border once
        out << border;
        printLine(out, headings, widths); // headings go first
        out << border;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            printLine(out, rows[r], widths);
        }
        if (!rows.empty()) { // the line under the headings is enough if there are no rows
            out << border;
        }
        out << "(" << rows.size() // how many rows?
            << (rows.size() == 1 ? " row)" : " rows)") << '\n';
    }

private:
    // Save the headings and the grid until we are ready to print.
    std::vector<std::string> headings;
    std::vector<std::vector<std::string> > rows;

    // check all the values before printing
    // each column has to fit its heading and its longest value
    std::vector<std::size_t> columnWidths() const {
        std::vector<std::size_t> widths(headings.size(), 0);
        for (std::size_t c = 0; c < headings.size(); ++c) {
            widths[c] = headings[c].size(); // start with the length of the heading
        }
        for (std::size_t r = 0; r < rows.size(); ++r) {
            for (std::size_t c = 0; c < rows[r].size() && c < widths.size(); ++c) {
                if (rows[r][c].size() > widths[c]) {
                    widths[c] = rows[r][c].size(); // this value needs more room
                }
            }
        }
        return widths;
    }

    std::string makeBorder(const std::vector<std::size_t>& widths) const {
        std::string border = "+"; // start the border with a plus
        for (std::size_t width : widths) {
            border.append(width + 2, '-'); // an extra space on each side
            border += '+';
        }
        return border + '\n';
    }

    // Start the row with a bar. Print each value with its padding, then another bar.
    void printLine(std::ostream& out, const std::vector<std::string>& cells,
                   const std::vector<std::size_t>& widths) const {
        out << "|"; // start the row with a bar
        for (std::size_t c = 0; c < widths.size(); ++c) {
            std::string cell = (c < cells.size()) ? cells[c] : ""; // leave it blank if the row is missing a value
            out << " " << cell
                << std::string(widths[c] - cell.size(), ' ') // pad to the column width
                << " |";
        }
        out << '\n';
    }
};

// Save the result table and the number of rows changed here. Source: Codex.
struct CommandResult {
    ResultTable table;
    std::uint64_t affectedRows = 0;
};

// ---------------------------------------------------------------------------
// MySqlFacade
// The rest of the program sends all its SQL through sqlCommand.
// Codex adapted the connection and result reading from Justin's program.
class MySqlFacade {
public:
    // Connect to the KU MySQL server.
    explicit MySqlFacade(const std::string& password) {

        sql::mysql::MySQL_Driver* driver = sql::mysql::get_mysql_driver_instance();
        const std::string account = "348f26_f969t007";
        connection.reset(driver->connect("tcp://mysql.eecs.ku.edu:3306", account, password));
        connection->setSchema(account); // pick my database on that server
        statement.reset(connection->createStatement()); // create one statement to send the SQL
    }

    // All SQL goes through this method. Return the rows or the count MySQL gives us.
    CommandResult sqlCommand(std::string sqlCommandText) {
        CommandResult result;
        if (!statement->execute(sqlCommandText)) { // did MySQL give us a table?
            result.affectedRows = statement->getUpdateCount(); // if no table, get the rows affected
            return result;
        }

        // Get the headings, then fill in the grid.
        // print NULL if a value is missing
        std::unique_ptr<sql::ResultSet> rows(statement->getResultSet());
        sql::ResultSetMetaData* metadata = rows->getMetaData(); // info about the result columns
        const unsigned int columns = metadata->getColumnCount();
        for (unsigned int column = 1; column <= columns; ++column) { // MySQL starts at column 1
            result.table.addHeading(metadata->getColumnLabel(column).asStdString());
        }
        while (rows->next()) {
            std::vector<std::string> values; // start an empty row in the grid
            for (unsigned int column = 1; column <= columns; ++column) {
                values.push_back(rows->isNull(column)
                    ? "NULL" : rows->getString(column).asStdString());
            }
            result.table.addRow(std::move(values)); // save the whole row without copying it
        }
        return result;
    }

private:
    // The statement gets cleaned up before the connection closes.
    std::unique_ptr<sql::Connection> connection;
    std::unique_ptr<sql::Statement> statement;
};

// ---------------------------------------------------------------------------
// TableDefinition
// Take one CSV file and turn it into one INSERT.
// Codex adapted Justin's table setup for the CSVs.
class TableDefinition {
public:

    // Save the CREATE command and read the CSV to get the INSERT ready.
    TableDefinition(const std::string& tableName, const std::string& createStatement,
                    const std::string& csvFile, const std::vector<std::string>& columns)
        : name(tableName), createSql(createStatement), insertSql(readInsert(csvFile, columns)) {}

    // Drop the old copy, create the table again and load the starting rows.
    void rebuild(MySqlFacade& db) const {
        db.sqlCommand("DROP TABLE IF EXISTS " + name);
        db.sqlCommand(createSql);
        std::uint64_t inserted = 0;
        if (!insertSql.empty()) {
            inserted = db.sqlCommand(insertSql).affectedRows;
        }
        std::cout << "  " << name << ": created, " << inserted << " rows inserted\n"; // print how many rows went in
    }

private:
    std::string name;
    std::string createSql;
    std::string insertSql;

    // Cut the extra spaces off the front and back.
    static std::string trim(const std::string& value) {
        const std::size_t first = value.find_first_not_of(" \t\r");
        if (first == std::string::npos) {
            return "";
        }
        const std::size_t last = value.find_last_not_of(" \t\r");
        return value.substr(first, last - first + 1);
    }

    // Read one CSV line and keep the values in the same order as the file.
    static std::vector<std::string> parseRow(const std::string& line, const std::string& location) {
        std::vector<std::string> fields;
        std::size_t position = 0;
        while (true) {
            std::string value;
            const std::size_t start = line.find_first_not_of(" \t", position);
            // commas inside quotes stay in the value
            if (start != std::string::npos && line[start] == '"') {
                position = start + 1;
                while (true) {
                    const std::size_t quote = line.find('"', position);
                    if (quote == std::string::npos) {
                        throw std::runtime_error(location + ": unterminated quoted field.");
                    }
                    value.append(line, position, quote - position);
                    position = quote + 1;
                    if (position == line.size() || line[position] != '"') {
                        break;
                    }
                    value += '"'; // two quotes in the CSV become one
                    ++position;
                }
                position = line.find_first_not_of(" \t\r", position);
                if (position != std::string::npos && line[position] != ',') {
                    throw std::runtime_error(location + ": expected a comma after the quoted field.");
                }
            } else {
                const std::size_t comma = line.find(',', position); // without quotes, the next comma ends the value
                const std::size_t length = comma == std::string::npos ? comma : comma - position;
                value = trim(line.substr(position, length));
                position = comma;
            }
            fields.push_back(value); // keep blanks so the columns line up
            if (position == std::string::npos) {
                return fields;
            }
            ++position; // go past the comma
        }
    }

    // Use NULL for a blank value. Put the other values in hex so quotes
    // and backslashes stay part of the text. Convert the hire date for MySQL.
    static std::string sqlValue(const std::string& value, const std::string& column) {
        if (value.empty()) {
            return "NULL";
        }

        const char digits[] = "0123456789ABCDEF";
        std::string expression = "CONVERT(X'";
        for (unsigned char byte : value) {
            expression += digits[byte >> 4];
            expression += digits[byte & 0x0F];
        }
        expression += "' USING utf8mb4)";
        if (column == "FacHireDate") {
            return "STR_TO_DATE(" + expression + ", '%c/%e/%Y')";
        }
        return expression;
    }

    // Check that the CSV headings have the right names and are in order.
    std::string readInsert(const std::string& csvFile,
                           const std::vector<std::string>& columns) const {
        std::ifstream csv(csvFile);
        std::string line;
        if (!std::getline(csv, line)) {
            throw std::runtime_error("Cannot read the header of " + csvFile + ".");
        }
        if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) {
            line.erase(0, 3); // remove the extra bytes at the start if the file has them
        }
        if (parseRow(line, csvFile + ":1") != columns) {
            throw std::runtime_error(csvFile + ": unexpected column names or order.");
        }

        // Put the column names in CSV order. Student ZIP is last in the CSV,
        // so naming the columns here makes sure the ZIP goes in the right spot.
        std::string insert = "INSERT INTO " + name + " (";
        for (std::size_t column = 0; column < columns.size(); ++column) {
            if (column != 0) {
                insert += ", ";
            }
            insert += columns[column];
        }
        insert += ") VALUES ";

        std::size_t lineNumber = 1;
        bool hasRows = false;
        while (std::getline(csv, line)) {
            ++lineNumber;
            if (trim(line).empty()) { // skip blank lines
                continue;
            }
            const std::string location = csvFile + ":" + std::to_string(lineNumber); // keep the filename and line number for errors
            const std::vector<std::string> values = parseRow(line, location);
            if (values.size() != columns.size()) {
                throw std::runtime_error(location + ": wrong number of fields.");
            }
            // each set of parentheses after VALUES is one row
            if (hasRows) {
                insert += ", "; // comma between rows
            }
            insert += '('; // start one row of VALUES
            for (std::size_t column = 0; column < columns.size(); ++column) {
                if (column != 0) {
                    insert += ", ";
                }
                insert += sqlValue(values[column], columns[column]);
            }
            insert += ')';
            hasRows = true;
        }
        if (!csv.eof() || csv.bad()) {
            throw std::runtime_error("Error reading " + csvFile + ".");
        }
        return hasRows ? insert : ""; // no rows to add if the file only has headings
    }
};

// ---------------------------------------------------------------------------
// DatabaseInitializer
// Read all five CSVs before dropping any tables. If a file is missing,
// the old tables are still there. Schemas from the handout, setup adapted
// from Justin's code with Codex.
class DatabaseInitializer {
public:
    // Each section has the CREATE command, the file and its column order.
    // The 8 at the end of the names keeps these separate from Assignment 7.
    DatabaseInitializer() : tables{

        // ----- Student8 -----
        {"Student8", "CREATE TABLE Student8 (StdNo CHAR(11), StdFirstName VARCHAR(50), "
            "StdLastName VARCHAR(50), StdCity VARCHAR(50), StdState CHAR(2), StdZip CHAR(10), "
            "StdMajor CHAR(6), StdClass CHAR(6), StdGPA DECIMAL(3,2) DEFAULT 0, PRIMARY KEY (StdNo))",
            "student.csv", {"StdNo", "StdFirstName", "StdLastName", "StdCity", "StdState",
                            "StdMajor", "StdClass", "StdGPA", "StdZip"}},

        // ----- Faculty8 -----
        {"Faculty8", "CREATE TABLE Faculty8 (FacNo CHAR(11), FacFirstName VARCHAR(30), "
            "FacLastName VARCHAR(30), FacCity VARCHAR(30), FacState CHAR(2), FacDept CHAR(10), "
            "FacRank CHAR(4), FacSalary DECIMAL(10,2), FacSupervisor CHAR(11), FacHireDate DATE, "
            "FacZipCode CHAR(10), PRIMARY KEY (FacNo))",
            "faculty.csv", {"FacNo", "FacFirstName", "FacLastName", "FacCity", "FacState", "FacDept",
                            "FacRank", "FacSalary", "FacSupervisor", "FacHireDate", "FacZipCode"}},

        // ----- Course8 -----
        {"Course8", "CREATE TABLE Course8 (CourseNo CHAR(6), CrsDesc VARCHAR(50), "
            "CrsUnits INTEGER, PRIMARY KEY (CourseNo))",
            "course.csv", {"CourseNo", "CrsDesc", "CrsUnits"}},

        // ----- Offering8 -----
        {"Offering8", "CREATE TABLE Offering8 (OfferNo INTEGER, CourseNo CHAR(6), OffTerm CHAR(6), "
            "OffYear INTEGER, OffLocation VARCHAR(30), OffTime VARCHAR(10), FacNo CHAR(11), "
            "OffDays CHAR(6) DEFAULT 'MW', PRIMARY KEY (OfferNo))",
            "offering.csv", {"OfferNo", "CourseNo", "OffTerm", "OffYear", "OffLocation", "OffTime",
                             "FacNo", "OffDays"}},

        // ----- Enrollment8 -----
        // The offering number and student ID together identify one grade.
        {"Enrollment8", "CREATE TABLE Enrollment8 (OfferNo INTEGER, StdNo CHAR(11), "
            "EnrGrade DECIMAL(3,2), PRIMARY KEY (OfferNo, StdNo))",
            "enrollment.csv", {"OfferNo", "StdNo", "EnrGrade"}}
    } {}

    // Run setup for all five tables. Leave a blank line before question 1.
    void rebuildAll(MySqlFacade& db) const {
        std::cout << "Creating and loading tables...\n";
        for (const TableDefinition& table : tables) {
            table.rebuild(db);
        }
        std::cout << '\n';
    }

private:
    std::vector<TableDefinition> tables;
};

// ---------------------------------------------------------------------------
// QueryTask
// Holds one question from the assignment. From Justin's code, changed by
// Codex to send everything through the Facade.
class QueryTask {
public:
    QueryTask(int queryNumber, const std::string& queryText, const std::string& selectStatement)
        : number(queryNumber), text(queryText), selectSql(selectStatement) {}

    // Save any SQL that needs to change the data before the SELECT.
    QueryTask& before(const std::string& modificationStatement) {
        modifications.push_back(modificationStatement);
        return *this;
    }

    // Print the question and run any changes first.
    // The SELECT comes after, so the table shows the updated data.
    void run(MySqlFacade& db, std::ostream& out) const {
        out << number << ". " << text << '\n';
        for (std::size_t i = 0; i < modifications.size(); ++i) {
            std::uint64_t affected = db.sqlCommand(modifications[i]).affectedRows;
            out << "(" << affected // how many rows changed?
                << (affected == 1 ? " row affected)" : " rows affected)") << '\n';
        }
        db.sqlCommand(selectSql).table.print(out); // show the result after any changes
        out << '\n'; // blank line before the next question
    }

private:
    int number; // question number
    std::string text; // wording from the assignment
    std::string selectSql; // gets the rows to print
    std::vector<std::string> modifications; // changes to run first, if there are any
};

// ---------------------------------------------------------------------------
// QueryCatalog
// Run these twelve queries in assignment order. The wording and queries
// come from Justin's Assignment 7 and were adapted by Codex for the 8 tables.
// Updated question 7 with Codex to use IDs.
class QueryCatalog {
public:
    QueryCatalog() {

        // Q1. Show student records for the IS major.
        tasks.push_back(QueryTask(1,
            "Retrieve all student information for those whose major is 'IS' from the Student table.",
            "SELECT * FROM Student8 WHERE StdMajor = 'IS'"));

        // Q2. Count enrollment records for each student and keep counts above two.
        tasks.push_back(QueryTask(2,
            "Retrieve the student numbers (StdNo) of students who have enrolled in more than two courses from the Enrollment table.",
            "SELECT StdNo FROM Enrollment8 GROUP BY StdNo HAVING COUNT(*) > 2 ORDER BY StdNo"));

        // Q3. The assignment includes anyone hired in 2010 or earlier.
        tasks.push_back(QueryTask(3,
            "List the first and last names of all professors from the Faculty table who have been employed for more than 15 years as of 2025, including those hired in 2010 or earlier.",
            "SELECT FacFirstName, FacLastName FROM Faculty8 WHERE YEAR(FacHireDate) <= 2010 "
            "ORDER BY FacLastName, FacFirstName"));

        // Q4. Show each course number once even if it has multiple summer offerings.
        tasks.push_back(QueryTask(4,
            "Retrieve all course numbers from the Offering table that were offered in Summer 2020.",
            "SELECT DISTINCT CourseNo FROM Offering8 WHERE OffTerm = 'SUMMER' AND OffYear = 2020"));

        // Q5: use the first five ZIP digits so ZIP+4 still counts
        tasks.push_back(QueryTask(5,
            "List the first and last names of all professors from the Faculty table who live in Zip code 98114.",
            "SELECT FacFirstName, FacLastName FROM Faculty8 WHERE FacZipCode LIKE '98114%' "
            "ORDER BY FacLastName, FacFirstName"));

        // Q6. Find the largest GPA below the highest one.
        tasks.push_back(QueryTask(6,
            "Retrieve the second-highest GPA from the Student table.",
            "SELECT MAX(StdGPA) AS SecondHighestGPA FROM Student8 "
            "WHERE StdGPA < (SELECT MAX(StdGPA) FROM Student8)"));

        // Q7: check the ID so two different people with the same name do not count.
        tasks.push_back(QueryTask(7,
            "Retrieve the first and last names of individuals who appear in both the Student and Faculty tables.",
            "SELECT S.StdFirstName AS FirstName, S.StdLastName AS LastName "
            "FROM Student8 S INNER JOIN Faculty8 F "
            "ON S.StdNo = F.FacNo ORDER BY S.StdNo"));

        // Q8: keep students with no enrollments so they show up with a count of 0
        tasks.push_back(QueryTask(8,
            "Retrieve the student number (StdNo), first and last names, and the number of selected courses from the Student and Enrollment tables.",
            "SELECT S.StdNo, S.StdFirstName, S.StdLastName, COUNT(E.OfferNo) AS NumCourses "
            "FROM Student8 S LEFT JOIN Enrollment8 E ON S.StdNo = E.StdNo "
            "GROUP BY S.StdNo, S.StdFirstName, S.StdLastName ORDER BY S.StdNo"));

        // Q9. Sort salaries from highest to lowest and keep the first three.
        tasks.push_back(QueryTask(9,
            "Retrieve the first and last names of professors, along with their salaries, for the top three highest-paid professors from the Faculty table.",
            "SELECT FacFirstName, FacLastName, FacSalary FROM Faculty8 ORDER BY FacSalary DESC LIMIT 3"));

        // Q10. Add Alice as a junior CS student, then show the student table.
        tasks.push_back(QueryTask(10,
            "Insert a junior CS student named ALICE SMITH from TOPEKA, KS, Zip 66610-1234, with student number 888-88-8888 and a GPA of 3.85 into the Student table. Then display the updated table using SELECT * FROM Student.",
            "SELECT * FROM Student8")
            .before("INSERT INTO Student8 (StdNo, StdFirstName, StdLastName, StdCity, StdState, StdZip, "
                    "StdMajor, StdClass, StdGPA) VALUES ('888-88-8888', 'ALICE', 'SMITH', 'TOPEKA', 'KS', "
                    "'66610-1234', 'CS', 'JR', 3.85)"));

        // Q11. Show students whose IDs have no enrollment record.
        tasks.push_back(QueryTask(11,
            "Retrieve all student information from the Student table for students who do not have any enrollment records in the Enrollment table.",
            "SELECT * FROM Student8 S WHERE NOT EXISTS "
            "(SELECT 1 FROM Enrollment8 E WHERE E.StdNo = S.StdNo)"));

        // Q12. Use Bob's ID and name to find his record, change his address, and show the table.
        tasks.push_back(QueryTask(12,
            "Student BOB NORBERT has moved to Overland Park, Kansas (KS). Update the StdCity and StdZip fields in the Student table to reflect this change, and then display the updated table using SELECT * FROM Student.",
            "SELECT * FROM Student8")
            .before("UPDATE Student8 SET StdCity = 'OVERLAND PARK', StdState = 'KS', StdZip = '66210' "
                    "WHERE StdNo = '124-56-7890' AND StdFirstName = 'BOB' AND StdLastName = 'NORBERT'"));
    }

    // Run all twelve questions in order using the same Facade.
    void runAll(MySqlFacade& db, std::ostream& out) const {
        for (std::size_t i = 0; i < tasks.size(); ++i) {
            tasks[i].run(db, out);
        }
    }

private:
    std::vector<QueryTask> tasks;
};

// ---------------------------------------------------------------------------
// Assignment8App
// Connect, set up the tables and run all twelve questions.
// From Justin's program, changed with Codex.
class Assignment8App {
public:
    // main() calls this to run the assignment and report whether it worked.
    int run() const {
        try {
            const PasswordPrompt prompt;
            MySqlFacade database(prompt.read());
            std::cout << "Connected to tcp://mysql.eecs.ku.edu:3306, database "
                      << "348f26_f969t007.\n\n";
            // Only keep the INSERT commands during setup. They go away
            // before the questions start.
            {
                const DatabaseInitializer initializer; // get the five INSERTs ready first
                initializer.rebuildAll(database);
            } // the INSERTs go away here
            const QueryCatalog queries;
            queries.runAll(database, std::cout);
            return 0; // the whole report ran
        } catch (const sql::SQLException& error) { // SQL errors have a code and state too
            std::cerr << "MySQL error: " << error.what()
                      << " (MySQL error code " << error.getErrorCode()
                      << ", SQLState " << error.getSQLState() << ")\n";
            return 1; // tell the shell the run failed
        } catch (const std::exception& error) { // other errors just need the message
            std::cerr << "Error: " << error.what() << '\n';
            return 1;
        }
    }
};

// ---------------------------------------------------------------------------
// Program entry point
// From Justin's code and Codex.
int main() {
    const Assignment8App app; // create app
    return app.run(); // run it and pass the status back
}
