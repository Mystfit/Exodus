// Named values which are kept between sessions, in an XML file
#ifndef __SETTINGS_H__
#define __SETTINGS_H__
#include <map>
#include <string>

class Settings
{
public:
	Settings(const std::string& path);
	void Load();
	bool Save() const;

	std::string Get(const std::string& name, const std::string& defaultValue = "") const;
	int GetInt(const std::string& name, int defaultValue) const;
	void Set(const std::string& name, const std::string& value);
	void SetInt(const std::string& name, int value);

private:
	std::string _path;
	std::map<std::string, std::string> _values;
};

#endif
