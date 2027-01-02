/**
 * @file shell.h
 * @brief This module provides a simple command line interface (CLI) for running specific commands within a program.
 * 
 * The `shell` module allows users to execute commands in a CLI environment, useful for debugging and tool development.
 * Users can register new commands, execute them, display help for commands, maintain a history of commands, and run shell scripts.
 * 
 * This module is designed for use in tool and debug environments. It is not intended for use in actual games, as there is no serial console in such scenarios.
 * The primary purpose of this module is for debugging, and its usage is optional.
 * 
 * Example usage:
 * @code
 * #include <iostream>
 * #include <memory>
 * #include <string>
 * #include <vector>
 * #include "shell.h"
 * 
 * // Custom command class. The help text is given at construction, so the
 * // built-in `help` command can list it without running the command.
 * class CMyShellCmd : public CShellCmd {
 * public:
 *     CMyShellCmd() : CShellCmd("mycmd", "Usage: mycmd [options]\n") {}
 * 
 *     int vOnMain(const std::vector<str16>& tokens) override {
 *         if (ShowHelp(tokens)) {   // "mycmd --help"
 *             return 0;
 *         }
 *         // Command execution logic here
 *         std::cout << "My Command Executed with tokens: ";
 *         for (const auto& token : tokens) {
 *             std::cout << token.c_str() << " ";
 *         }
 *         std::cout << std::endl;
 *         return 0;
 *     }
 * };
 * 
 * int main() {
 *     CShellObj shell;
 * 
 *     // Register custom command
 *     shell.Register(new CMyShellCmd());
 * 
 *     // Execute shell script
 *     auto script = std::make_shared<std::string>("mycmd arg1 arg2\nhelp\nclear\n");
 *     shell.ExecShellScript(script);
 * 
 *     // Simulate command input
 *     std::vector<u32> inputs = {'m', 'y', 'c', 'm', 'd', ' ', 'a', 'r', 'g', '1', ' ', 'a', 'r', 'g', '2', B8_HIF_KB_CODE_ENTER};
 *     for (u32 input : inputs) {
 *         shell.Input(input);
 *     }
 * 
 *     return 0;
 * }
 * @endcode
 */
#pragma once
#include <memory>
#include <stdio.h>
#include <cobj.h>
#include <cstr.h>
#include <vector>
#include <string>
class CShellObj;
class CShellCmd{
  friend  class CShellObj;
  str16 _name;
  std::string _help;
  /**
   * @brief This method is called to execute the main functionality of the command.
   * @param tokens The command line arguments passed to the command.
   * @return The return value indicates the success or failure of the command.
   */
  virtual int vOnMain( const std::vector< str16 >& tokens )=0;
protected:
  CShellObj* _pShellObj = nullptr;
  /**
   * @brief Prints this command's help. Must not have side effects.
   *
   * The built-in `help` command calls this for every registered command
   * (it never calls vOnMain()), and ShowHelp(tokens) calls it for
   * "<command> --help". The default prints the text given to the constructor
   * or SetHelp(), or "(no help text)" when there is none. Override it when
   * the help is generated (e.g. from an argument parser).
   */
  virtual void  vOnHelp();
  /**
   * @brief Sets (replaces) the help text printed by the default vOnHelp().
   * @param help_ The help text; it is copied. Printed verbatim ('%' is not special).
   */
  void  SetHelp( const char* help_ );
  /**
   * @brief If the tokens contain "--help", prints this command's help (vOnHelp()).
   * @param tokens The command line arguments passed to the command.
   * @return Returns true if help was displayed, false otherwise.
   */
  bool  ShowHelp( const std::vector< str16 >& tokens );
  /**
   * @brief If the tokens contain "--help", prints the given help message.
   *
   * Older form: the text is only known while the command runs, so the
   * built-in `help` command cannot list it (it shows "(no help text)").
   * Prefer giving the text to the constructor and calling ShowHelp(tokens).
   *
   * @param tokens The command line arguments passed to the command.
   * @param help The help message to display. Printed verbatim ('%' is not special).
   * @return Returns true if help was displayed, false otherwise.
   */
  bool  ShowHelp( const std::vector< str16 >& tokens , const char* help );
public:
  /**
   * @brief Executes the command with the provided tokens.
   * @param tokens The command line arguments passed to the command.
   * @return The return value indicates the success or failure of the command.
   */
  int   Main( const std::vector< str16 >& tokens ){
    return  vOnMain( tokens );
  }
  /**
   * @brief Constructor for CShellCmd.
   * @param name_ The name of the command.
   * @param help_ The help text shown by `help` and "<command> --help"
   *              (optional; see vOnHelp()).
   */
  CShellCmd( const char* name_ , const char* help_ = nullptr );
  virtual ~CShellCmd(){}
};

class CHelpShellCmd;
class ImplCShellObj;
class CShellObj : public CObj {
  friend  class CHelpShellCmd;
  ImplCShellObj* _impl;
  bool  _no_history_registration = false;
  void  vOnStep() override;
  int   _Parse();
  void  _SetLineBuff( const char* sz );
  void  _ShowAllHelp();
public:
  /**
   * @brief Displays the command prompt.
   */
  void  Prompt();
  /**
   * @brief Retrieves a list of available commands.
   * @return A vector of available command names.
   */
  std::vector< str16 >  GetAvailableCommands();
  /**
   * @brief Registers a new command with the shell.
   * @param cmd_ The command to register.
   */
  void  Register( CShellCmd* cmd_ );
  /**
   * @brief Processes an input keycode.
   * @param keycode_ The keycode to process.
   */
  void  Input( u32 keycode_ );
  /**
   * @brief Executes a shell script.
   * @param script_ The script to execute.
   */
  void  ExecShellScript( std::shared_ptr< std::string > script_ );
  CShellObj();
  ~CShellObj();
};
