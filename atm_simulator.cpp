// ATM Simulator REST backend.
// Existing structures retained: a BST for ordered account listing and a
// singly linked list for each account's transaction history.
// Custom structures added: hash table, undo stack, and customer queue.

#include <cctype>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>

#include "third_party/httplib.h"
#include "third_party/json.hpp"

using namespace std;
using json = nlohmann::json;

string currentTimestamp();

enum class UndoType {
    Deposit,
    Withdraw,
    TransferOut,
    TransferIn
};

struct UndoRecord {
    UndoType type;
    double amount;
    int otherAccount;
    int transferId;
};

// A custom linked stack holds each account's undo records.
struct UndoNode {
    UndoRecord value;
    UndoNode* next;

    explicit UndoNode(const UndoRecord& record) : value(record), next(nullptr) {}
};

class UndoStack {
private:
    UndoNode* topNode;

public:
    UndoStack() : topNode(nullptr) {}

    ~UndoStack() {
        UndoRecord ignored;
        while (pop(ignored)) {
        }
    }

    // Push inserts the newest undo record at the top in O(1) time.
    void push(const UndoRecord& record) {
        UndoNode* node = new UndoNode(record);
        node->next = topNode;
        topNode = node;
    }

    // Pop removes the newest undo record in O(1) time.
    bool pop(UndoRecord& record) {
        if (topNode == nullptr) {
            return false;
        }
        UndoNode* removed = topNode;
        record = removed->value;
        topNode = removed->next;
        delete removed;
        return true;
    }

    // Peek reads the latest record without removing it.
    const UndoRecord* peek() const {
        return topNode == nullptr ? nullptr : &topNode->value;
    }

    bool empty() const {
        return topNode == nullptr;
    }

    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;
};

// One node in an account's singly linked transaction history.
struct Transaction {
    int id;
    string type;
    string description;
    double amount;
    string timestamp;
    int otherAccount;
    int transferId;
    Transaction* next;

    Transaction(
        int transactionId,
        const string& transactionType,
        const string& transactionDescription,
        double transactionAmount,
        int relatedAccount,
        int relatedTransfer
    ) : id(transactionId),
        type(transactionType),
        description(transactionDescription),
        amount(transactionAmount),
        timestamp(currentTimestamp()),
        otherAccount(relatedAccount),
        transferId(relatedTransfer),
        next(nullptr) {}
};

struct Account {
    int accNo;
    int pin;
    string name;
    double balance;
    int failedAttempts;
    bool locked;
    int nextTransactionId;
    Transaction* historyHead;
    Account* left;
    Account* right;
    UndoStack undoStack;

    Account(int number, int accountPin, const string& accountName, double startingBalance)
        : accNo(number),
          pin(accountPin),
          name(accountName),
          balance(startingBalance),
          failedAttempts(0),
          locked(false),
          nextTransactionId(1),
          historyHead(nullptr),
          left(nullptr),
          right(nullptr) {}

    ~Account() {
        Transaction* current = historyHead;
        while (current != nullptr) {
            Transaction* removed = current;
            current = current->next;
            delete removed;
        }
    }

    // Insert a history entry at the front of the singly linked list in O(1).
    Transaction* addTransaction(
        const string& type,
        double amount,
        const string& description,
        int otherAccount = 0,
        int transferId = 0
    ) {
        Transaction* transaction = new Transaction(
            nextTransactionId++,
            type,
            description,
            amount,
            otherAccount,
            transferId
        );
        transaction->next = historyHead;
        historyHead = transaction;
        return transaction;
    }

    // Convert the newest-first linked list into a JSON array for the API.
    json historyAsJson() const {
        json result = json::array();
        for (Transaction* current = historyHead; current != nullptr; current = current->next) {
            json item = {
                {"id", current->id},
                {"type", current->type},
                {"description", current->description},
                {"amount", current->amount},
                {"timestamp", current->timestamp}
            };
            if (current->otherAccount != 0) {
                item["other_account"] = current->otherAccount;
            }
            if (current->transferId != 0) {
                item["transfer_id"] = current->transferId;
            }
            result.push_back(item);
        }
        return result;
    }

    Account(const Account&) = delete;
    Account& operator=(const Account&) = delete;
};

json publicAccountData(const Account* account);

// Custom separate-chaining hash table: account number -> Account pointer.
struct HashNode {
    int key;
    Account* value;
    HashNode* next;

    HashNode(int accountNumber, Account* account)
        : key(accountNumber), value(account), next(nullptr) {}
};

class AccountHashTable {
private:
    static const int bucketCount = 17;
    HashNode* buckets[bucketCount];

    int indexFor(int key) const {
        return key % bucketCount;
    }

public:
    AccountHashTable() {
        for (int i = 0; i < bucketCount; ++i) {
            buckets[i] = nullptr;
        }
    }

    ~AccountHashTable() {
        for (int i = 0; i < bucketCount; ++i) {
            HashNode* current = buckets[i];
            while (current != nullptr) {
                HashNode* removed = current;
                current = current->next;
                delete removed;
            }
        }
    }

    // Insert adds an account to its bucket chain, or updates an existing key.
    void insert(int key, Account* value) {
        const int index = indexFor(key);
        for (HashNode* current = buckets[index]; current != nullptr; current = current->next) {
            if (current->key == key) {
                current->value = value;
                return;
            }
        }
        HashNode* node = new HashNode(key, value);
        node->next = buckets[index];
        buckets[index] = node;
    }

    // Search follows only the matching bucket's chain.
    Account* search(int key) const {
        for (HashNode* current = buckets[indexFor(key)]; current != nullptr; current = current->next) {
            if (current->key == key) {
                return current->value;
            }
        }
        return nullptr;
    }

    // Delete removes a matching key from its collision chain.
    bool erase(int key) {
        const int index = indexFor(key);
        HashNode* current = buckets[index];
        HashNode* previous = nullptr;
        while (current != nullptr) {
            if (current->key == key) {
                if (previous == nullptr) {
                    buckets[index] = current->next;
                } else {
                    previous->next = current->next;
                }
                delete current;
                return true;
            }
            previous = current;
            current = current->next;
        }
        return false;
    }

    AccountHashTable(const AccountHashTable&) = delete;
    AccountHashTable& operator=(const AccountHashTable&) = delete;
};

// A custom FIFO linked queue for customers waiting to use the ATM.
struct QueueNode {
    Account* account;
    QueueNode* next;

    explicit QueueNode(Account* customer) : account(customer), next(nullptr) {}
};

class CustomerQueue {
private:
    QueueNode* frontNode;
    QueueNode* rearNode;
    int count;

public:
    CustomerQueue() : frontNode(nullptr), rearNode(nullptr), count(0) {}

    ~CustomerQueue() {
        while (dequeue() != nullptr) {
        }
    }

    // Enqueue adds a customer at the rear in O(1) time.
    void enqueue(Account* account) {
        QueueNode* node = new QueueNode(account);
        if (rearNode == nullptr) {
            frontNode = node;
            rearNode = node;
        } else {
            rearNode->next = node;
            rearNode = node;
        }
        ++count;
    }

    // Dequeue removes the oldest customer from the front in O(1) time.
    Account* dequeue() {
        if (frontNode == nullptr) {
            return nullptr;
        }
        QueueNode* removed = frontNode;
        Account* account = removed->account;
        frontNode = frontNode->next;
        if (frontNode == nullptr) {
            rearNode = nullptr;
        }
        delete removed;
        --count;
        return account;
    }

    // Peek returns the next customer without removing them.
    Account* peek() const {
        return frontNode == nullptr ? nullptr : frontNode->account;
    }

    int size() const {
        return count;
    }

    CustomerQueue(const CustomerQueue&) = delete;
    CustomerQueue& operator=(const CustomerQueue&) = delete;
};

// The original BST is retained for ordered account listing.
class Bank {
private:
    Account* root;
    AccountHashTable accountIndex;
    int nextTransferId;

    // Insert into the retained BST so accounts can also be listed in order.
    Account* insertIntoTree(Account* node, Account* account) {
        if (node == nullptr) {
            return account;
        }
        if (account->accNo < node->accNo) {
            node->left = insertIntoTree(node->left, account);
        } else if (account->accNo > node->accNo) {
            node->right = insertIntoTree(node->right, account);
        }
        return node;
    }

    void appendAccountsInOrder(Account* node, json& output) const {
        if (node == nullptr) {
            return;
        }
        appendAccountsInOrder(node->left, output);
        output.push_back(publicAccountData(node));
        appendAccountsInOrder(node->right, output);
    }

    void deleteTree(Account* node) {
        if (node == nullptr) {
            return;
        }
        deleteTree(node->left);
        deleteTree(node->right);
        delete node;
    }

public:
    CustomerQueue waitingCustomers;

    Bank() : root(nullptr), nextTransferId(1) {}

    ~Bank() {
        deleteTree(root);
    }

    // Insert an account in the BST and the hash table's fast-lookup index.
    bool addAccount(int number, int pin, const string& name, double balance) {
        if (accountIndex.search(number) != nullptr) {
            return false;
        }
        Account* account = new Account(number, pin, name, balance);
        root = insertIntoTree(root, account);
        accountIndex.insert(number, account);
        return true;
    }

    // Search accounts by number through the custom hash table.
    Account* find(int number) const {
        return accountIndex.search(number);
    }

    json allAccountsInOrder() const {
        json result = json::array();
        appendAccountsInOrder(root, result);
        return result;
    }

    int makeTransferId() {
        return nextTransferId++;
    }

    bool undo(Account* account, string& errorMessage) {
        const UndoRecord* latest = account->undoStack.peek();
        if (latest == nullptr) {
            errorMessage = "There is no transaction to undo.";
            return false;
        }
        const UndoRecord record = *latest;

        if (record.type == UndoType::Deposit) {
            if (account->balance < record.amount) {
                errorMessage = "This deposit cannot be undone because the funds have been spent.";
                return false;
            }
            account->balance -= record.amount;
            UndoRecord removed;
            account->undoStack.pop(removed);
            account->addTransaction("Undo Deposit", record.amount, "Undid the most recent deposit");
            return true;
        }

        if (record.type == UndoType::Withdraw) {
            account->balance += record.amount;
            UndoRecord removed;
            account->undoStack.pop(removed);
            account->addTransaction("Undo Withdrawal", record.amount, "Undid the most recent withdrawal");
            return true;
        }

        Account* other = find(record.otherAccount);
        if (other == nullptr) {
            errorMessage = "The other account for this transfer was not found.";
            return false;
        }
        const UndoRecord* otherLatest = other->undoStack.peek();
        if (otherLatest == nullptr || otherLatest->transferId != record.transferId) {
            errorMessage = "Undo newer transactions on both accounts before reversing this transfer.";
            return false;
        }

        Account* sender = record.type == UndoType::TransferOut ? account : other;
        Account* recipient = record.type == UndoType::TransferOut ? other : account;
        if (recipient->balance < record.amount) {
            errorMessage = "This transfer cannot be undone because the recipient has spent the funds.";
            return false;
        }

        recipient->balance -= record.amount;
        sender->balance += record.amount;
        UndoRecord removed;
        account->undoStack.pop(removed);
        other->undoStack.pop(removed);
        account->addTransaction(
            "Undo Transfer",
            record.amount,
            "Transfer reversal with account " + to_string(other->accNo),
            other->accNo,
            record.transferId
        );
        other->addTransaction(
            "Undo Transfer",
            record.amount,
            "Transfer reversal with account " + to_string(account->accNo),
            account->accNo,
            record.transferId
        );
        return true;
    }
};

string currentTimestamp() {
    static mutex timeMutex;
    const time_t now = time(nullptr);
    tm timeInfo;
    {
        lock_guard<mutex> lock(timeMutex);
        const tm* local = localtime(&now);
        if (local == nullptr) {
            return "unknown";
        }
        timeInfo = *local;
    }
    ostringstream output;
    output << put_time(&timeInfo, "%Y-%m-%dT%H:%M:%S");
    return output.str();
}

json publicAccountData(const Account* account) {
    return {
        {"account_number", account->accNo},
        {"name", account->name},
        {"balance", account->balance}
    };
}

json transactionData(const Transaction* transaction) {
    json result = {
        {"id", transaction->id},
        {"type", transaction->type},
        {"description", transaction->description},
        {"amount", transaction->amount},
        {"timestamp", transaction->timestamp}
    };
    if (transaction->otherAccount != 0) {
        result["other_account"] = transaction->otherAccount;
    }
    if (transaction->transferId != 0) {
        result["transfer_id"] = transaction->transferId;
    }
    return result;
}

void sendJson(httplib::Response& response, int status, const json& body) {
    response.status = status;
    response.set_content(body.dump(), "application/json");
}

void sendSuccess(
    httplib::Response& response,
    const string& message,
    const json& data,
    int status = 200
) {
    sendJson(response, status, {
        {"success", true},
        {"message", message},
        {"data", data}
    });
}

void sendError(httplib::Response& response, int status, const string& message) {
    sendJson(response, status, {
        {"success", false},
        {"message", message},
        {"error", message}
    });
}

bool parseJsonBody(const httplib::Request& request, httplib::Response& response, json& body) {
    body = json::parse(request.body, nullptr, false);
    if (body.is_discarded() || !body.is_object()) {
        sendError(response, 400, "Request body must be a valid JSON object.");
        return false;
    }
    return true;
}

bool parseIntegerText(const string& text, int& value) {
    if (text.empty()) {
        return false;
    }
    for (char character : text) {
        if (!isdigit(static_cast<unsigned char>(character))) {
            return false;
        }
    }
    errno = 0;
    char* end = nullptr;
    const long parsed = strtol(text.c_str(), &end, 10);
    if (errno == ERANGE || end == text.c_str() || *end != '\0' || parsed > INT_MAX) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

bool readIntegerField(const json& body, const string& field, int& value) {
    if (!body.contains(field)) {
        return false;
    }
    const json& item = body[field];
    if (item.is_string()) {
        return parseIntegerText(item.get<string>(), value);
    }
    if (item.is_number_unsigned()) {
        const unsigned long long parsed = item.get<unsigned long long>();
        if (parsed > static_cast<unsigned long long>(INT_MAX)) {
            return false;
        }
        value = static_cast<int>(parsed);
        return true;
    }
    if (item.is_number_integer()) {
        const long long parsed = item.get<long long>();
        if (parsed < 0 || parsed > INT_MAX) {
            return false;
        }
        value = static_cast<int>(parsed);
        return true;
    }
    return false;
}

bool readPinField(const json& body, int& pin) {
    if (!body.contains("pin")) {
        return false;
    }
    string digits;
    const json& item = body["pin"];
    if (item.is_string()) {
        digits = item.get<string>();
    } else if (item.is_number_integer()) {
        digits = item.dump();
    } else {
        return false;
    }
    if (digits.size() != 4) {
        return false;
    }
    for (char digit : digits) {
        if (!isdigit(static_cast<unsigned char>(digit))) {
            return false;
        }
    }
    return parseIntegerText(digits, pin);
}

bool readAmountField(const json& body, double& amount) {
    if (!body.contains("amount")) {
        return false;
    }
    const json& item = body["amount"];
    if (item.is_number()) {
        amount = item.get<double>();
    } else if (item.is_string()) {
        const string text = item.get<string>();
        istringstream input(text);
        if (!(input >> amount)) {
            return false;
        }
        char extraCharacter;
        if (input >> extraCharacter) {
            return false;
        }
    } else {
        return false;
    }
    return std::isfinite(amount) && amount > 0;
}

bool accountFromPath(
    const httplib::Request& request,
    httplib::Response& response,
    int& accountNumber
) {
    if (request.matches.size() < 2 || !parseIntegerText(request.matches[1].str(), accountNumber)) {
        sendError(response, 400, "Invalid account number.");
        return false;
    }
    return true;
}

Account* requireAccount(Bank& bank, int accountNumber, httplib::Response& response) {
    Account* account = bank.find(accountNumber);
    if (account == nullptr) {
        sendError(response, 404, "Account not found.");
    }
    return account;
}

int main() {
    Bank bank;
    mutex bankMutex;
    bank.addAccount(1001, 1234, "Ali", 5000.00);
    bank.addAccount(1002, 4321, "Sara", 8000.00);
    bank.addAccount(1003, 1111, "Ahmed", 2000.00);
    bank.addAccount(1004, 2468, "Maya", 1200.00);

    httplib::Server server;

    // CORS headers let a locally served frontend make requests to this API.
    server.set_pre_routing_handler([](const httplib::Request& request, httplib::Response& response) {
        response.set_header("Access-Control-Allow-Origin", "*");
        response.set_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
        response.set_header("Access-Control-Allow-Headers", "Content-Type");
        response.set_header("Access-Control-Max-Age", "86400");
        if (request.method == "OPTIONS") {
            response.status = 204;
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });

    server.Post("/api/login", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        json body;
        if (!parseJsonBody(request, response, body)) {
            return;
        }
        int accountNumber = 0;
        int pin = 0;
        if (!readIntegerField(body, "account_number", accountNumber) || !readPinField(body, pin)) {
            sendError(response, 400, "Provide an account number and a 4-digit PIN.");
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account == nullptr) {
            return;
        }
        if (account->locked) {
            sendError(response, 423, "This account is locked after three incorrect PIN attempts.");
            return;
        }
        if (account->pin != pin) {
            ++account->failedAttempts;
            if (account->failedAttempts >= 3) {
                account->locked = true;
                sendError(response, 423, "Incorrect PIN. The account is now locked.");
                return;
            }
            sendError(
                response,
                401,
                "Incorrect PIN. " + to_string(3 - account->failedAttempts) + " attempt(s) remaining."
            );
            return;
        }
        account->failedAttempts = 0;
        sendSuccess(response, "Login successful.", publicAccountData(account));
    });

    server.Get(R"(/api/accounts/(\d+)/balance)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account != nullptr) {
            sendSuccess(response, "Balance retrieved.", {
                {"account_number", account->accNo},
                {"balance", account->balance}
            });
        }
    });

    server.Post(R"(/api/accounts/(\d+)/deposit)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account == nullptr) {
            return;
        }
        json body;
        double amount = 0;
        if (!parseJsonBody(request, response, body)) {
            return;
        }
        if (!readAmountField(body, amount)) {
            sendError(response, 400, "Amount must be a positive number.");
            return;
        }
        account->balance += amount;
        Transaction* transaction = account->addTransaction(
            "Deposit", amount, "Cash deposited"
        );
        account->undoStack.push({UndoType::Deposit, amount, 0, 0});
        sendSuccess(response, "Deposit completed.", {
            {"balance", account->balance},
            {"transaction", transactionData(transaction)}
        });
    });

    server.Post(R"(/api/accounts/(\d+)/withdraw)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account == nullptr) {
            return;
        }
        json body;
        double amount = 0;
        if (!parseJsonBody(request, response, body)) {
            return;
        }
        if (!readAmountField(body, amount)) {
            sendError(response, 400, "Amount must be a positive number.");
            return;
        }
        if (amount > account->balance) {
            sendError(response, 400, "Insufficient funds for this withdrawal.");
            return;
        }
        account->balance -= amount;
        Transaction* transaction = account->addTransaction(
            "Withdraw", amount, "Cash withdrawn"
        );
        account->undoStack.push({UndoType::Withdraw, amount, 0, 0});
        sendSuccess(response, "Withdrawal completed.", {
            {"balance", account->balance},
            {"transaction", transactionData(transaction)}
        });
    });

    server.Post(R"(/api/accounts/(\d+)/transfer)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* sender = requireAccount(bank, accountNumber, response);
        if (sender == nullptr) {
            return;
        }
        json body;
        if (!parseJsonBody(request, response, body)) {
            return;
        }
        int recipientNumber = 0;
        double amount = 0;
        if (!readIntegerField(body, "to_account", recipientNumber) ||
            !readAmountField(body, amount)) {
            sendError(response, 400, "Provide a valid destination account and positive amount.");
            return;
        }
        Account* recipient = requireAccount(bank, recipientNumber, response);
        if (recipient == nullptr) {
            return;
        }
        if (sender == recipient) {
            sendError(response, 400, "You cannot transfer money to the same account.");
            return;
        }
        if (amount > sender->balance) {
            sendError(response, 400, "Insufficient funds for this transfer.");
            return;
        }

        const int transferId = bank.makeTransferId();
        sender->balance -= amount;
        recipient->balance += amount;
        Transaction* sent = sender->addTransaction(
            "Transfer Out",
            amount,
            "Transfer sent to account " + to_string(recipient->accNo),
            recipient->accNo,
            transferId
        );
        Transaction* received = recipient->addTransaction(
            "Transfer In",
            amount,
            "Transfer received from account " + to_string(sender->accNo),
            sender->accNo,
            transferId
        );
        sender->undoStack.push({UndoType::TransferOut, amount, recipient->accNo, transferId});
        recipient->undoStack.push({UndoType::TransferIn, amount, sender->accNo, transferId});

        sendSuccess(response, "Transfer completed.", {
            {"balance", sender->balance},
            {"recipient_balance", recipient->balance},
            {"transaction", transactionData(sent)},
            {"recipient_transaction", transactionData(received)}
        });
    });

    server.Get(R"(/api/accounts/(\d+)/history)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account != nullptr) {
            sendSuccess(response, "Transaction history retrieved.", account->historyAsJson());
        }
    });

    server.Post(R"(/api/accounts/(\d+)/undo)", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        int accountNumber = 0;
        if (!accountFromPath(request, response, accountNumber)) {
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account == nullptr) {
            return;
        }
        string errorMessage;
        if (!bank.undo(account, errorMessage)) {
            sendError(response, 400, errorMessage);
            return;
        }
        Transaction* latest = account->historyHead;
        sendSuccess(response, "The most recent transaction was undone.", {
            {"balance", account->balance},
            {"transaction", transactionData(latest)}
        });
    });

    server.Post("/api/queue/join", [&bank, &bankMutex](const httplib::Request& request, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        json body;
        int accountNumber = 0;
        if (!parseJsonBody(request, response, body)) {
            return;
        }
        if (!readIntegerField(body, "account_number", accountNumber)) {
            sendError(response, 400, "A valid account number is required.");
            return;
        }
        Account* account = requireAccount(bank, accountNumber, response);
        if (account == nullptr) {
            return;
        }
        bank.waitingCustomers.enqueue(account);
        Account* next = bank.waitingCustomers.peek();
        sendSuccess(response, "Added to the waiting queue.", {
            {"joined", {{"account_number", account->accNo}, {"name", account->name}}},
            {"next_customer", {
                {"account_number", next->accNo},
                {"name", next->name}
            }},
            {"waiting_count", bank.waitingCustomers.size()}
        }, 201);
    });

    server.Get("/api/queue", [&bank, &bankMutex](const httplib::Request&, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        Account* next = bank.waitingCustomers.peek();
        json nextCustomer = nullptr;
        if (next != nullptr) {
            nextCustomer = {
                {"account_number", next->accNo},
                {"name", next->name}
            };
        }
        sendSuccess(response, "Queue status retrieved.", {
            {"next_customer", nextCustomer},
            {"waiting_count", bank.waitingCustomers.size()}
        });
    });

    server.Post("/api/queue/next", [&bank, &bankMutex](const httplib::Request&, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        Account* served = bank.waitingCustomers.dequeue();
        if (served == nullptr) {
            sendError(response, 400, "The waiting queue is empty.");
            return;
        }
        Account* next = bank.waitingCustomers.peek();
        json nextCustomer = nullptr;
        if (next != nullptr) {
            nextCustomer = {
                {"account_number", next->accNo},
                {"name", next->name}
            };
        }
        sendSuccess(response, "Served the next customer in the queue.", {
            {"served_customer", {
                {"account_number", served->accNo},
                {"name", served->name}
            }},
            {"next_customer", nextCustomer},
            {"waiting_count", bank.waitingCustomers.size()}
        });
    });

    // The retained BST provides sorted traversal for this optional account-list route.
    server.Get("/api/accounts", [&bank, &bankMutex](const httplib::Request&, httplib::Response& response) {
        lock_guard<mutex> lock(bankMutex);
        sendSuccess(response, "Accounts retrieved in account-number order.", bank.allAccountsInOrder());
    });

    server.set_error_handler([](const httplib::Request&, httplib::Response& response) {
        if (response.body.empty()) {
            sendError(response, response.status, "API route not found.");
        }
    });

    cout << "ATM REST API listening at http://127.0.0.1:5000\n";
    cout << "Demo accounts: 1001 / 1234, 1002 / 4321, 1003 / 1111, 1004 / 2468\n";
    cout << "Press Ctrl+C to stop the server.\n";
    if (!server.listen("127.0.0.1", 5000)) {
        cerr << "Could not start the ATM API on port 5000.\n";
        return 1;
    }
    return 0;
}
